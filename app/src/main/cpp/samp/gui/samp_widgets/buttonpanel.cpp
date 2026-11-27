#include "../../main.h"
#include "../gui.h"
#include "../../game/game.h"
#include "../../net/netgame.h"
#include "../../net/localplayer.h"
#include "../../vendor/imgui/imgui.h"
#include "../../cef/CEFBridge.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

extern UI* pUI;

bool bNeedEnterVehicle = false;
// Mantido para compatibilidade com o desenho de CButton legado.
bool OpenButton = false;

namespace
{
    enum class NexionControlIcon
    {
        Settings,
        Radio,
        Chat,
        Text
    };

    class HudControlButton : public Widget
    {
    public:
        HudControlButton(NexionControlIcon icon, const std::string& caption = "")
            : m_icon(icon), m_caption(caption)
        {
        }

        void setCallback(const std::function<void()>& callback)
        {
            m_callback = callback;
        }

        virtual void performLayout() override
        {
            // O painel pode ocupar uma area maior, mas os controles permanecem
            // compactos como os botoes de atalho abaixo do minimapa.
            const float edge = UISettings::fontSize() * 2.0f;
            this->setFixedSize(ImVec2(edge, edge));
        }

        virtual void draw(ImGuiRenderer* renderer) override
        {
            const ImVec2 pos = absolutePosition();
            const ImVec2 end = pos + size();
            const ImColor background = focused()
                    ? UISettings::buttonFocusedColor()
                    : UISettings::buttonColor();
            const ImColor iconColor = ImColor(1.0f, 1.0f, 1.0f, 0.96f);
            const ImVec2 center = pos + size() * 0.50f;
            const float unit = ImMin(width(), height());

            renderer->drawRoundedRect(pos, end, background, unit * 0.20f, true);

            switch (m_icon)
            {
                case NexionControlIcon::Settings:
                {
                    const float half = unit * 0.22f;
                    const float gap = unit * 0.16f;
                    renderer->drawLine(ImVec2(center.x - half, center.y - gap), ImVec2(center.x + half, center.y - gap), iconColor, 2.0f);
                    renderer->drawLine(ImVec2(center.x - half, center.y),       ImVec2(center.x + half, center.y),       iconColor, 2.0f);
                    renderer->drawLine(ImVec2(center.x - half, center.y + gap), ImVec2(center.x + half, center.y + gap), iconColor, 2.0f);
                    break;
                }

                case NexionControlIcon::Radio:
                {
                    const float outer = unit * 0.24f;
                    const float inner = unit * 0.09f;
                    renderer->drawRoundedRect(ImVec2(center.x - outer, center.y - outer),
                                              ImVec2(center.x + outer, center.y + outer),
                                              iconColor, outer, false, 2.0f);
                    renderer->drawRoundedRect(ImVec2(center.x - inner, center.y - inner),
                                              ImVec2(center.x + inner, center.y + inner),
                                              iconColor, inner, true);
                    break;
                }

                case NexionControlIcon::Chat:
                {
                    const float halfW = unit * 0.25f;
                    const float halfH = unit * 0.19f;
                    const ImVec2 bubbleMin(center.x - halfW, center.y - halfH);
                    const ImVec2 bubbleMax(center.x + halfW, center.y + halfH);
                    renderer->drawRoundedRect(bubbleMin, bubbleMax, iconColor, unit * 0.08f, false, 2.0f);
                    renderer->drawTriangle(ImVec2(center.x - halfW * 0.15f, bubbleMax.y),
                                           ImVec2(center.x + halfW * 0.20f, bubbleMax.y),
                                           ImVec2(center.x - halfW * 0.06f, bubbleMax.y + unit * 0.13f),
                                           iconColor, true);
                    break;
                }

                case NexionControlIcon::Text:
                {
                    const ImVec2 textSize = renderer->calculateTextSize(m_caption, UISettings::fontSize() * 0.62f);
                    renderer->drawText(center - textSize * 0.50f, iconColor, m_caption, false, UISettings::fontSize() * 0.62f);
                    break;
                }
            }
        }

        virtual void touchPopEvent() override
        {
            if (m_callback) m_callback();
        }

    private:
        NexionControlIcon m_icon;
        std::string m_caption;
        std::function<void()> m_callback;
    };
}

void ButtonPanel::performLayout()
{
    // Os tres controles ficam ao lado direito do radar, acompanhando a
    // curvatura do circulo desenhado pelo NexionMiniMap. Usamos a mesma
    // escala uniforme do radar (min(DisplaySize / 1920x1080)) para que os
    // botoes acompanhem exatamente a borda do circulo em qualquer resolucao.
    ImGuiIO& io = ImGui::GetIO();
    const float scale = std::min(io.DisplaySize.x / 1920.0f, io.DisplaySize.y / 1080.0f);
    if (scale <= 0.0f) return;

    // Mesmos valores usados em nexion_minimap.cpp: centro (margin+radius) e raio 146*scale.
    const float radarRadius = 146.0f * scale;
    const float radarMargin = 26.0f * scale;
    const ImVec2 radarCenter(radarMargin + radarRadius, radarMargin + radarRadius);

    // Botoes proporcionais ao radar (e nao ao fontSize, que escala demais em
    // telas verticais e fazia os botoes cobrirem o mapa).
    const float buttonEdge = 72.0f * scale;

    // Arco do lado direito do circulo (0 graus = direita, negativo = cima),
    // perto do radar e com espaco visivel entre os botoes.
    static const float kAnglesDeg[3] = { -32.0f, 0.0f, 32.0f };
    static const float kGaps[3] = { 55.0f, 55.0f, 55.0f };
    const float kPi = 3.14159265358979f;
    const ImVec2 panelOrigin = absolutePosition();

    for (size_t i = 0; i < children().size() && i < 3; ++i)
    {
        Widget* child = children()[i];
        child->performLayout();
        child->setFixedSize(ImVec2(buttonEdge, buttonEdge));

        const float angle = kAnglesDeg[i] * kPi / 180.0f;
        const float arcRadius = radarRadius + kGaps[i] * scale;
        const ImVec2 arcPoint(
            radarCenter.x + arcRadius * std::cos(angle),
            radarCenter.y + arcRadius * std::sin(angle));

        // Centraliza o botao no ponto do arco, relativo ao painel.
        child->setPosition(ImVec2(
            arcPoint.x - panelOrigin.x - child->width() * 0.5f,
            arcPoint.y - panelOrigin.y - child->height() * 0.5f));
    }
}

ButtonPanel::ButtonPanel()
        : Layout(Orientation::HORIZONTAL)
{
    setPadding(0.0f);
    setSpacing(UISettings::fontSize() * 0.18f);

    auto* settingsButton = new HudControlButton(NexionControlIcon::Settings);
    auto* radioButton = new HudControlButton(NexionControlIcon::Radio);
    auto* chatButton = new HudControlButton(NexionControlIcon::Chat);

    // Apenas o primeiro atalho abre o menu nativo de configurações.
    settingsButton->setCallback([]()
    {
        if (pUI && pUI->settingsmenu())
        {
            pUI->settingsmenu()->show();
        }
    });
    radioButton->setCallback([this]()
    {
        openActionWheel();
    });
    chatButton->setCallback([]()
    {
        if (pUI && pUI->chat())
        {
            pUI->chat()->setVisible(!pUI->chat()->visible());
        }
    });

    m_bSettings = settingsButton;
    m_bRadio = radioButton;
    m_bChat = chatButton;

    this->addChild(m_bSettings);
    this->addChild(m_bRadio);
    this->addChild(m_bChat);
}


// ==========================================
// VOLTS RP - RODA NATIVA DE ACOES
// ==========================================

void ButtonPanel::openActionWheel()
{
    if (m_wheelOpen)
    {
        m_wheelOpen = false;
        return;
    }

    m_wheelOpen = true;
    m_wheelOptions.clear();
    m_wheelPointer = ImVec2(-10000.0f, -10000.0f);

    // O servidor decide quais opcoes o jogador pode visualizar.
    CefSendNativeEvent("volts:wheelRequest", "{}");
}

void ButtonPanel::setWheelOptions(const std::string& options)
{
    if (options == "CLOSE")
    {
        m_wheelOpen = false;
        m_wheelOptions.clear();
        return;
    }

    m_wheelOptions.clear();

    size_t start = 0;
    while (start < options.size() && m_wheelOptions.size() < 6)
    {
        size_t end = options.find('|', start);
        if (end == std::string::npos) end = options.size();

        const std::string id = options.substr(start, end - start);
        WheelOption option;
        option.id = id;

        if (id == "staff")       { option.title = "STAFF";       option.glyph = "S"; }
        else if (id == "store")  { option.title = "LOJA";        option.glyph = "$"; }
        else if (id == "profile"){ option.title = "PERFIL";      option.glyph = "P"; }
        else if (id == "inventory") { option.title = "MOCHILA";  option.glyph = "M"; }
        else if (id == "emotes") { option.title = "DANCAS";      option.glyph = "E"; }
        else if (id == "faction") { option.title = "FAC / ORG";  option.glyph = "F"; }
        else if (id == "phone")  { option.title = "CELULAR";     option.glyph = "C"; }
        else { start = end + 1; continue; }

        m_wheelOptions.push_back(option);
        start = end + 1;
    }
}

int ButtonPanel::optionAt(const ImVec2& point) const
{
    if (m_wheelOptions.empty()) return -1;

    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const ImVec2 center(screen.x * 0.5f, screen.y * 0.5f);
    const float scale = std::max(0.45f, std::min(1.0f, std::min(screen.x, screen.y) / 640.0f));
    const float innerRadius = 96.0f * scale;
    const float outerRadius = 258.0f * scale;
    const float dx = point.x - center.x;
    const float dy = point.y - center.y;
    const float distance = std::sqrt(dx * dx + dy * dy);

    // Só seleciona quando o toque cai sobre a faixa das fatias.
    if (distance < innerRadius - 12.0f * scale || distance > outerRadius + 12.0f * scale)
        return -1;

    const float pi = 3.14159265358979f;
    float angle = std::atan2(dy, dx) * 180.0f / pi;
    angle += 90.0f; // primeira fatia começa no topo
    while (angle < 0.0f) angle += 360.0f;
    while (angle >= 360.0f) angle -= 360.0f;

    const float step = 360.0f / (float)m_wheelOptions.size();
    int selected = (int)std::floor((angle + step * 0.5f) / step);
    selected %= (int)m_wheelOptions.size();
    return selected;
}

void ButtonPanel::touchEvent(const ImVec2& pos, TouchType type)
{
    if (!m_wheelOpen)
    {
        Layout::touchEvent(pos, type);
        return;
    }

    // A roda e modal: nenhum toque atravessa para os controles do jogo.
    if (type == TouchType::push || type == TouchType::move)
    {
        m_wheelPointer = pos;
    }
    else if (type == TouchType::pop)
    {
        const int selected = optionAt(pos);
        if (selected >= 0 && selected < (int)m_wheelOptions.size())
        {
            const std::string id = m_wheelOptions[selected].id;
            m_wheelOpen = false;
            CefSendNativeEvent("volts:wheelSelect", id.c_str());
        }
        else
        {
            // Tocar fora dos itens fecha a roda.
            m_wheelOpen = false;
        }
        m_wheelPointer = ImVec2(-10000.0f, -10000.0f);
    }
}

void ButtonPanel::draw(ImGuiRenderer* renderer)
{
    Layout::draw(renderer);
    if (!m_wheelOpen) return;
    drawActionWheel(renderer);
}

void ButtonPanel::drawActionWheel(ImGuiRenderer*)
{
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    // Escala baseada no menor lado da tela: mantém a roda grande também em celular.
    const float scale = std::max(0.45f, std::min(1.0f, std::min(screen.x, screen.y) / 640.0f));
    const ImVec2 center(screen.x * 0.5f, screen.y * 0.5f);
    const float innerRadius = 96.0f * scale;
    const float outerRadius = 258.0f * scale;
    const float labelRadius = 178.0f * scale;
    const float pi = 3.14159265358979f;
    const int hovered = optionAt(m_wheelPointer);

    // Escurece levemente o mundo, mas deixa o cenário claramente visível.
    draw->AddRectFilled(ImVec2(0, 0), screen, IM_COL32(3, 6, 12, 92));

    if (m_wheelOptions.empty())
    {
        draw->AddCircleFilled(center, innerRadius, IM_COL32(12, 16, 24, 205), 64);
        const char* loading = "CARREGANDO...";
        const ImVec2 textSize = ImGui::CalcTextSize(loading);
        draw->AddText(ImVec2(center.x - textSize.x * 0.5f, center.y - textSize.y * 0.5f),
                      IM_COL32(245, 247, 250, 255), loading);
        return;
    }

    const float step = 2.0f * pi / (float)m_wheelOptions.size();
    const float gap = 0.035f;
    for (size_t i = 0; i < m_wheelOptions.size(); ++i)
    {
        const float middle = -pi * 0.5f + step * (float)i;
        const float a0 = middle - step * 0.5f + gap;
        const float a1 = middle + step * 0.5f - gap;
        const bool selected = hovered == (int)i;

        const ImU32 fill = selected ? IM_COL32(174, 27, 45, 218) : IM_COL32(13, 19, 29, 178);
        const ImU32 outline = selected ? IM_COL32(255, 83, 101, 245) : IM_COL32(190, 202, 218, 105);

        // Fatia em formato de arco, com transparência real e abertura central.
        draw->PathClear();
        draw->PathArcTo(center, outerRadius, a0, a1, 32);
        draw->PathArcTo(center, innerRadius, a1, a0, 32);
        draw->PathFillConvex(fill);

        draw->PathClear();
        draw->PathArcTo(center, outerRadius, a0, a1, 32);
        draw->PathArcTo(center, innerRadius, a1, a0, 32);
        draw->PathStroke(outline, true, selected ? 2.4f * scale : 1.2f * scale);

        const ImVec2 point(center.x + std::cos(middle) * labelRadius,
                           center.y + std::sin(middle) * labelRadius);
        const char* glyph = m_wheelOptions[i].glyph.c_str();
        const char* title = m_wheelOptions[i].title.c_str();
        const float glyphFont = 31.0f * scale;
        const float titleFont = 15.0f * scale;
        const ImVec2 glyphSize = ImGui::GetFont()->CalcTextSizeA(glyphFont, FLT_MAX, 0.0f, glyph);
        const ImVec2 titleSize = ImGui::GetFont()->CalcTextSizeA(titleFont, FLT_MAX, 0.0f, title);

        draw->AddText(ImGui::GetFont(), glyphFont,
                      ImVec2(point.x - glyphSize.x * 0.5f, point.y - 25.0f * scale),
                      IM_COL32(255, 255, 255, 255), glyph);
        draw->AddText(ImGui::GetFont(), titleFont,
                      ImVec2(point.x - titleSize.x * 0.5f, point.y + 13.0f * scale),
                      selected ? IM_COL32(255, 245, 246, 255) : IM_COL32(216, 224, 235, 245), title);
    }

    // Núcleo central translúcido, separado das fatias como na roda do GTA V.
    draw->AddCircleFilled(center, innerRadius - 5.0f * scale, IM_COL32(8, 12, 20, 198), 64);
    draw->AddCircle(center, innerRadius - 5.0f * scale, IM_COL32(225, 232, 242, 115), 64, 1.2f * scale);

    const char* brand = "VOLTS RP";
    const ImVec2 brandSize = ImGui::GetFont()->CalcTextSizeA(22.0f * scale, FLT_MAX, 0.0f, brand);
    draw->AddText(ImGui::GetFont(), 22.0f * scale,
                  ImVec2(center.x - brandSize.x * 0.5f, center.y - 17.0f * scale),
                  IM_COL32(255, 255, 255, 255), brand);

    const char* hint = hovered >= 0 ? m_wheelOptions[hovered].title.c_str() : "ESCOLHA UMA ACAO";
    const ImVec2 hintSize = ImGui::GetFont()->CalcTextSizeA(13.0f * scale, FLT_MAX, 0.0f, hint);
    draw->AddText(ImGui::GetFont(), 13.0f * scale,
                  ImVec2(center.x - hintSize.x * 0.5f, center.y + 12.0f * scale),
                  IM_COL32(190, 201, 216, 245), hint);
}
