
#include "world/entity/experience_orb.h"
#include "world/entity/experience.h"
#include "world/entity/entity_types.h"
#include "world/entity/local_player.h"
#include "world/level/level.h"
#include "world/level/world.h"
#include "world/level/chunk/chunk.h"
#include "world/level/tile/tile.h"
#include "nbt/compound_tag.h"
#include "util/mth.h"
#include <cmath>

static const int LIFETIME = 5 * 60 * 20;

void ExperienceOrb::init() {
    age = 0; throwTime = 0;
    health = 5; value = 0;
    followingPlayer = 0; followingTime = 0;
    entityRendererId = ER_EXPERIENCE_ORB_RENDERER;
    makeStepSound = false;
}

ExperienceOrb::ExperienceOrb(Level* level) : super(level) {
    init();
    setSize(0.25f, 0.25f);
    heightOffset = bbHeight / 2.0f;
}

ExperienceOrb::ExperienceOrb(Level* level, float x, float y, float z, int count) : super(level) {
    init();
    setSize(0.5f, 0.5f);
    heightOffset = bbHeight / 2.0f;
    setPos(x, y, z);
    xOld = xo = this->x; yOld = yo = this->y; zOld = zo = this->z;
    yRot = sharedRandom.nextFloat() * 360.0f;
    xd = (sharedRandom.nextFloat() * 0.2f - 0.1f) * 2;
    yd = (sharedRandom.nextFloat() * 0.2f) * 2;
    zd = (sharedRandom.nextFloat() * 0.2f - 0.1f) * 2;
    value = count;
}

void ExperienceOrb::tick() {
    xOld = x; yOld = y; zOld = z;
    super::tick();
    if (throwTime > 0) throwTime--;
    xo = x; yo = y; zo = z;

    // Clumps-style merge of already-spawned orbs. Once the pickup delay is
    // over, an orb with another orb inside the same 8-block radius used to
    // follow the player folds its value into the nearest one and removes
    // itself, so a mass kill collapses instead of leaving hundreds of
    // entities ticking and rendering. Server side only. The 32767 cap and
    // the age reset match spawnOne()/the short save field, so total XP is
    // conserved and the survivor is not immediately despawned. Each orb
    // performs at most one merge (it removes itself right after).
    if (!level->isClientSide && throwTime == 0) {
        static EntityList mates;
        const float mergeRadius = 8.0f;
        level->getEntitiesOfType(EntityTypes::IdExperienceOrb,
                                 bb.grow(mergeRadius, mergeRadius, mergeRadius), mates);
        ExperienceOrb* mate = 0;
        float bestDistSqr = mergeRadius * mergeRadius;
        for (size_t i = 0; i < mates.size(); i++) {
            ExperienceOrb* o = (ExperienceOrb*)mates[i];
            if (o == this || o->removed) continue;
            const float dx = o->x - x, dy = o->y - y, dz = o->z - z;
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < bestDistSqr && o->value + value <= 32767) {
                bestDistSqr = d2;
                mate = o;
            }
        }
        if (mate) {
            mate->value += value;
            mate->age = 0;
            remove();
            return;
        }
    }

    yd -= 0.03f;
    if (isLavaId(worldBlock(level->w, Mth::floor(x), Mth::floor(y), Mth::floor(z)))) {
        yd = 0.2f;
        xd = (sharedRandom.nextFloat() - sharedRandom.nextFloat()) * 0.2f;
        zd = (sharedRandom.nextFloat() - sharedRandom.nextFloat()) * 0.2f;
        level->playSound(this, "random.fizz", 0.4f, 2.0f + sharedRandom.nextFloat() * 0.4f);
    }
    checkInTile(x, (bb.y0 + bb.y1) / 2, z);

    const float maxDist = 8;
    if (followingPlayer && !level->isLocalPlayer(followingPlayer)) followingPlayer = 0;
    if (followingTime < tickCount - 20 + (entityId % 100)) {
        if (!followingPlayer || followingPlayer->distanceToSqr(this) > maxDist * maxDist)
            followingPlayer = level->getNearestPlayer(this, maxDist);
        followingTime = tickCount;
    }
    if (followingPlayer) {
        float xdd = (followingPlayer->x - x) / maxDist;
        float ydd = (followingPlayer->y + followingPlayer->getHeadHeight() - y) / maxDist;
        float zdd = (followingPlayer->z - z) / maxDist;
        float dd = sqrtf(xdd * xdd + ydd * ydd + zdd * zdd);
        float power = 1 - dd;
        if (power > 0) {
            power = power * power;
            xd += xdd / dd * power * 0.1f;
            yd += ydd / dd * power * 0.1f;
            zd += zdd / dd * power * 0.1f;
        }
    }

    move(xd, yd, zd);

    float friction = 0.98f;
    if (onGround) {
        friction = 0.6f * 0.98f;
        int t = level->getTile(Mth::floor(x), Mth::floor(bb.y0) - 1, Mth::floor(z));
        if (t > 0) friction = Tile::tiles[t]->slipperiness * 0.98f;
    }
    xd *= friction;
    yd *= 0.98f;
    zd *= friction;
    if (onGround) yd *= -0.9f;

    age++;
    if (age >= LIFETIME) remove();
}

bool ExperienceOrb::updateInWaterState() { return level->isInWater(this, bb); }

void ExperienceOrb::burn(int dmg) { hurt(DamageSource::inFire, dmg); }

bool ExperienceOrb::hurt(const DamageSource&, int damage) {
    markHurt();
    health -= damage;
    if (health <= 0) remove();
    return false;
}

void ExperienceOrb::playerTouch(Player* player) {
    if (level->isClientSide) return;
    // Remote orbs are collected by the server; local XP gain would be a
    // ghost reward (the server sends S1F Set Experience authoritatively).
    extern bool g_remoteWorld;
    if (g_remoteWorld) return;
    if (throwTime == 0 && player->takeXpDelay == 0) {
        player->takeXpDelay = 2;
        level->playSound(this, "random.orb", 0.1f,
                         0.5f * ((sharedRandom.nextFloat() - sharedRandom.nextFloat()) * 0.7f + 1.8f));
        player->increaseXp(value);
        remove();
    }
}

bool ExperienceOrb::shouldRender(float cx, float cy, float cz) {
    float dx = x - cx, dy = y - cy, dz = z - cz;
    if (dx * dx + dy * dy + dz * dz < 4) return false;
    return super::shouldRender(cx, cy, cz);
}

int ExperienceOrb::getIcon() const { return xpOrbIcon(value); }
int ExperienceOrb::getExperienceValue(int maxValue) { return xpOrbValue(maxValue); }

void ExperienceOrb::spawnOrbs(Level* level, float x, float y, float z, int amount) {
    if (level->isClientSide) return;
    while (amount > 0) {
        int n = getExperienceValue(amount);
        amount -= n;
        spawnOne(level, x, y, z, n);
    }
}

void ExperienceOrb::spawnOne(Level* level, float x, float y, float z, int value) {
    if (level->isClientSide) return;
    int live = 0;
    ExperienceOrb* near = 0;
    float best = 16.0f * 16.0f;
    for (size_t i = 0; i < level->entities.size(); i++) {
        Entity* e = level->entities[i];
        if (e->removed || e->getEntityTypeId() != EntityTypes::IdExperienceOrb) continue;
        live++;
        ExperienceOrb* o = (ExperienceOrb*)e;
        const float dx = o->x - x, dy = o->y - y, dz = o->z - z, d = dx * dx + dy * dy + dz * dz;
        if (d < best && o->value + value <= 32767) { best = d; near = o; }
    }
    const bool room = Entity::freeDropSlots() > 0 || Entity::hasFreeSlot();
    if (near && (live >= MAX_ORBS || !room)) { near->value += value; near->age = 0; return; }
    if (!room) return;
    level->addEntity(new ExperienceOrb(level, x, y, z, value));
}

void ExperienceOrb::addAdditonalSaveData(CompoundTag* tag) {
    tag->putShort("Health", (short)(health & 0xff));
    tag->putShort("Age", (short)age);
    tag->putShort("Value", (short)value);
}

void ExperienceOrb::readAdditionalSaveData(CompoundTag* tag) {
    health = tag->getShort("Health") & 0xff;
    age    = tag->getShort("Age");
    value  = tag->getShort("Value");
}

int ExperienceOrb::getEntityTypeId() const { return EntityTypes::IdExperienceOrb; }
