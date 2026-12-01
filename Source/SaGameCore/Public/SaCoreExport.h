#pragma once

#if defined(SA_CORE_SHARED) && defined(_WIN32)
#if defined(SA_CORE_BUILD)
#define SA_CORE_API __declspec(dllexport)
#else
#define SA_CORE_API __declspec(dllimport)
#endif
#elif defined(SA_CORE_SHARED) && defined(__GNUC__)
#define SA_CORE_API __attribute__((visibility("default")))
#else
#define SA_CORE_API
#endif

