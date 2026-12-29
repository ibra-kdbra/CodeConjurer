// The interface of older programs. New programs use hook/hook.hpp.
#pragma once

// This header adds only the name HookLib to a program. See hook/hook.hpp for the visibility.
#if defined(_WIN32)
#define HOOKLIB_VISIBILITY
#elif defined(HOOK_SHARED)
#define HOOKLIB_VISIBILITY __attribute__((visibility("default")))
#else
#define HOOKLIB_VISIBILITY __attribute__((visibility("hidden")))
#endif

namespace HookLib HOOKLIB_VISIBILITY {

enum HookType { JMP_LONG };

// Both functions return true only if the change is really in place.
bool InstallHook(void* targetFunction, void* hookAddress, HookType type);
bool RemoveHook(void* targetFunction);

}  // namespace HookLib

#undef HOOKLIB_VISIBILITY
