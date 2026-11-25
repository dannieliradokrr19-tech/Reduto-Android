#pragma once

#include <string>
#include <vector>

class ButtonPanel : public Layout
{
public:
    ButtonPanel();

    void performLayout() override;
    void draw(ImGuiRenderer* renderer) override;
    void touchEvent(const ImVec2& pos, TouchType type) override;

    // Recebe a lista validada pelo servidor via RPC 11.
    void setWheelOptions(const std::string& options);
    bool wheelOpen() const { return m_wheelOpen; }

    // Controles mantidos no HUD: tres botoes visuais (config, radio, chat).
    Widget* m_bSettings;
    Widget* m_bRadio;
    Widget* m_bChat;

private:
    struct WheelOption
    {
        std::string id;
        std::string title;
        std::string glyph;
    };

    void openActionWheel();
    int optionAt(const ImVec2& point) const;
    void drawActionWheel(ImGuiRenderer* renderer);

    bool m_wheelOpen = false;
    std::vector<WheelOption> m_wheelOptions;
    ImVec2 m_wheelPointer = ImVec2(-10000.0f, -10000.0f);
};
