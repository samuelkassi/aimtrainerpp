#pragma once
#include "Preferences.h"
#include "bakkesmod/plugin/PluginSettingsWindow.h"
#include "third_party/imgui/imgui.h"
#include <array>
#include <filesystem>

namespace aim::training
{
// Only ImGui and local copies are touched on the render thread.
class SettingsPage : public BakkesMod::Plugin::PluginSettingsWindow
{
    std::array<char, 4096> draft{};
    std::string lastFolder;
    bool invalidPath = false;

  public:
    std::string GetPluginName() override { return "Aim Trainer ++"; }
    void SetImGuiContext(uintptr_t context) override
    {
        ImGui::SetCurrentContext(reinterpret_cast<ImGuiContext *>(context));
    }

    template<class Set, class Reset>
    void renderPage(Preferences prefs, const std::string &destination, bool warning, bool active,
                    int made, int missed, Set set, Reset reset)
    {
        ImGui::PushID("aimtrainerpp");
        ImGui::TextUnformatted("Training");
        ImGui::Separator();
        if (ImGui::Checkbox("Count resets as misses", &prefs.countReset))
            set(resetName, prefs.countReset ? "1" : "0");
        ImGui::TextDisabled("Excluded resets are still saved to the CSV.");
        if (active)
        {
            if (ImGui::Button("Reset session"))
                reset();
            ImGui::SameLine();
            ImGui::Text("%d made   %d missed", made, missed);
            ImGui::TextWrapped("Reset clears session totals and streaks. All-time records and shots are kept.");
        }
        else
            ImGui::TextWrapped("Load Coco's Aim Training in Free Play to start a session.");

        ImGui::Spacing();
        ImGui::TextUnformatted("Overlay");
        ImGui::Separator();
        if (ImGui::Checkbox("Show overlay", &prefs.overlay))
            set(overlayName, prefs.overlay ? "1" : "0");
        if (!prefs.overlay)
            ImGui::TextDisabled("Shot tracking continues while hidden.");
        auto slider = [&](const char *label, const char *name, float value, float low = 0, float high = 1) {
            float percent = value * 100.f;
            if (ImGui::SliderFloat(label, &percent, low * 100.f, high * 100.f, "%.1f%%") && std::isfinite(percent))
                set(name, std::format("{:.5f}", std::clamp(percent / 100.f, low, high)));
        };
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * .55f);
        slider("Horizontal position", horizontalName, prefs.layout.x);
        slider("Vertical position", verticalName, prefs.layout.y);
        slider("Size", sizeName, prefs.layout.size, OverlayLayout::minSize, OverlayLayout::maxSize);
        ImGui::PopItemWidth();
        if (ImGui::Button("Restore layout"))
        {
            const OverlayLayout defaults;
            set(horizontalName, std::format("{}", defaults.x));
            set(verticalName, std::format("{}", defaults.y));
            set(sizeName, std::format("{}", defaults.size));
        }

        ImGui::Spacing();
        ImGui::TextUnformatted("Shot history");
        ImGui::Separator();
        ImGui::TextWrapped("CSV destination: %s", destination.c_str());
        if (warning)
            ImGui::TextColored(ImVec4(1.f, .55f, .4f, 1.f), "CSV warning. Check F6 for details.");
        const auto selectedFolder = [&] {
            return prefs.folder == "local" ? folderText(destination.substr(0, destination.find_last_of("\\/") + 1))
                                           : prefs.folder;
        };
        if (lastFolder != prefs.folder)
        {
            lastFolder = prefs.folder;
            draft.fill(0);
            const auto text = selectedFolder();
            if (text.size() < draft.size())
                std::copy(text.begin(), text.end(), draft.begin());
            invalidPath = false;
        }
        ImGui::PushItemWidth(-1.f);
        if (ImGui::InputTextWithHint("##folder", "Full path to a CSV folder", draft.data(), draft.size()))
            invalidPath = false;
        ImGui::PopItemWidth();
        if (ImGui::Button("Apply folder"))
        {
            const auto folder = folderText(draft.data());
            invalidPath = !absoluteFolder(folder);
            if (!invalidPath)
                set(folderName, folder == selectedFolder() ? prefs.folder : folder);
        }
        ImGui::SameLine();
        if (ImGui::Button("Use default folder"))
        {
            draft.fill(0);
            lastFolder.clear();
            invalidPath = false;
            set(folderName, "local");
        }
        if (invalidPath)
            ImGui::TextColored(ImVec4(1.f, .55f, .4f, 1.f), "Enter an absolute folder path without quotes.");
        ImGui::TextWrapped("Changes apply to future shots. Existing files stay in place.");
        ImGui::PopID();
    }
};
} // namespace aim::training
