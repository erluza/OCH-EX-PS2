#pragma once
#include <cstddef>

#ifdef __cplusplus
extern "C" {
#endif

bool ps2NetInitOnce(char* err, std::size_t err_cap);

#ifdef __cplusplus
}
#endif
