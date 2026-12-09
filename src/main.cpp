// FarCry3 - ReXGlue Recompiled Project

#include <cstdlib>
#include <filesystem>
#include <memory>

#include <imgui.h>
#include <rex/app/title_app.h>
#include "bundle_resources.h"
#include <rex/settings_registry.h>
#include <rex/ui/ui_system.h>

#include "generated/default/FarCry3_init.h"

class CreditDialog final : public rex::ui::DialogBase {
 public:
  bool Draw(ImGuiIO& io) override {
    const char* text = "Port by Srishant Kumar";
    ImVec2 sz = ImGui::CalcTextSize(text);
    ImVec2 pos(io.DisplaySize.x - sz.x - 14.0f, io.DisplaySize.y - sz.y - 10.0f);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    dl->AddRectFilled(ImVec2(pos.x - 8.0f, pos.y - 4.0f),
                      ImVec2(pos.x + sz.x + 8.0f, pos.y + sz.y + 4.0f),
                      IM_COL32(12, 8, 28, 175), 4.0f);
    dl->AddText(pos, IM_COL32(255, 255, 255, 240), text);
    return true;
  }
  bool NeedsContinuousPaint() const override { return false; }
};

class FarCry3App : public rex::app::TitleApp {
 public:
  FarCry3App() : TitleApp("FarCry3", kPPCImageConfig) {}

 protected:
  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    auto res = TitleApp::OnTitleLaunch(title);
    if (res && !credit_added_) {
      credit_added_ = true;
      GetUI().AddDialog(std::make_unique<CreditDialog>());
    }
    return res;
  }

#ifdef __APPLE__
  rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
    setenv("MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS", "0", 0);
    auto configured = TitleApp::OnConfigure(settings);
    if (!configured) return configured;
    if (const char* home = std::getenv("HOME")) {
      const auto root = std::filesystem::path(home) / "Library/Application Support/FarCry3";
      auto paths = settings.SetText(rex::SettingLayer::kTitle, "app.root", root.string());
      if (!paths) return paths;
    }
    const auto resources = BundleResources();
    auto mappings = settings.SetText(rex::SettingLayer::kTitle, "hid.sdl.mappings_file",
                                     (resources / "gamecontrollerdb.txt").string());
    if (!mappings) return mappings;
    auto defaults = settings.Load(resources / "FarCry3.toml", rex::SettingLayer::kTitle);
    if (!defaults) return defaults;
#if !TARGET_OS_IOS
    if (auto mnk = settings.SetText(rex::SettingLayer::kTitle, "hid.mnk_mode", "true"); !mnk) {
      return mnk;
    }
#endif
    return settings.SetText(rex::SettingLayer::kTitle, "title.game_root", (resources / "game-performance").string());
  }
#endif

 private:
  bool credit_added_ = false;
};

#if defined(__APPLE__) && TARGET_OS_IOS
#include <SDL3/SDL_main.h>
#endif
REX_TITLE_APP(FarCry3App)
