#pragma once

#include <rex/platform/file.h>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

inline std::filesystem::path BundleResources() {
#if defined(__APPLE__) && TARGET_OS_IOS
  return rex::platform::GetExecutableFolder();
#else
  return rex::platform::GetExecutableFolder().parent_path() / "Resources";
#endif
}
