
#ifndef MCPSP_CLIENT_GUI_SCREENS_SCREEN_H
#define MCPSP_CLIENT_GUI_SCREENS_SCREEN_H

#include "client/gui/screens/menu.h"

class Screen {
public:
    virtual ~Screen() {}

    virtual void render(MenuState& s);

    virtual void renderBackground(MenuState& s);

    virtual void renderContent(MenuState& s) = 0;
    virtual void handleInput(MenuState& s, unsigned int pressed, unsigned int held) = 0;

    virtual int tutorialState() const { return -1; }
};

void createFormReset(MenuState& s);
Screen& lceHostScreen();
Screen& pauseScreen();

Screen& gameInfoScreen();
void gameInfoOpen();
Screen& craftScreen();

Screen& lceInventoryScreen();
void lceInventoryOpen();

void lceInventoryRemoved();

Screen& lceCreativeScreen();
void lceCreativeOpen();
void lceCreativeRemoved();

class FurnaceTileEntity;
Screen& lceFurnaceScreen();

bool lcePointerScreenUp();

bool lceWorldBehindUp();
void lceFurnaceOpen(FurnaceTileEntity* fe);
void lceFurnaceRemoved();
void lceFurnaceOpenRemote(unsigned char windowId, const char* title);
void lceFurnaceRemoteClose(unsigned char windowId);
bool lceFurnaceRemoteIsOpen();
unsigned char lceFurnaceRemoteWindowId();
void lceFurnaceRemoteSetSlot(int slot, int blockId, int count, int damage);
void lceFurnaceRemoteClearSlot(int slot);
void lceFurnaceRemoteSetProperty(int property, int value);

class Container;
Screen& lceChestScreen();
bool lceChestScreenIs(const Screen* s);
void lceChestOpen(Container* c);
void lceChestRemoved();
void lceChestOpenRemote(const char* title, int slots, unsigned char windowId);
void lceChestRemoteClose(unsigned char windowId);
bool lceChestRemoteIsOpen();
unsigned char lceChestRemoteWindowId();
void lceChestRemoteSetSlot(int slot, int blockId, int count, int damage);
void lceChestRemoteClearSlot(int slot);

Screen& lceRemoteCraftScreen();
void lceRemoteCraftOpen(unsigned char windowId, const char* title);
void lceRemoteCraftClose(unsigned char windowId);
bool lceRemoteCraftIsOpen();
unsigned char lceRemoteCraftWindowId();
void lceRemoteCraftSetSlot(int slot, int blockId, int count, int damage);
void lceRemoteCraftClearSlot(int slot);
void lceRemoteSimpleOpen(const char* type, unsigned char windowId, const char* title);
void lceRemoteSimpleClose(unsigned char windowId);
bool lceRemoteSimpleIsOpen();
bool lceRemoteSimpleAnyOpen();
unsigned char lceRemoteSimpleWindowId();
int lceRemoteSimpleContainerSlots();
void lceRemoteSimpleSetSlot(int slot, int blockId, int count, int damage);
void lceRemoteSimpleClearSlot(int slot);
void lceRemoteSimpleSetProperty(int property, int value);
void lceRemoteSimpleSetTradeList(const void* tradeListPacket);
bool lceRemoteAnvilIsOpen();
void lceRemoteAnvilSetName(const char* utf8);

void lceBrewingOpenRemote(unsigned char windowId, const char* title);
void lceBrewingRemoteClose(unsigned char windowId);
bool lceBrewingRemoteIsOpen();
unsigned char lceBrewingRemoteWindowId();
void lceBrewingRemoteSetSlot(int slot, int blockId, int count, int damage);
void lceBrewingRemoteClearSlot(int slot);
void lceBrewingRemoteSetProperty(int property, int value);

Screen& lceTradingScreen();
void lceTradingRemoved();
Screen& inBedScreen();
Screen& deadScreen();
Screen& endPoemScreen();
Screen& signScreen();

Screen* menuScreen(AppScreen which);
Screen* overlayScreen();

#endif
