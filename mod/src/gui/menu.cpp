#include "menu.h"

#include <Windows.h>
#include <shellapi.h>
#include <commdlg.h>
#include <imgui.h>
#include <imgui_internal.h> // ImGuiItemFlags_MixedValue for the group checkboxes
#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>       // _stricmp, for the language buttons
#include <functional>
#include <ctime>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../core/checklist.h"
#include "../core/craftgraph.h"
#include "../core/craftroute.h"
#include "../core/locpack.h"
#include "../core/itemdb.h"
#include "../core/itemstats.h"
#include "../core/creaturedb.h"
#include "../core/log.h"
#include "../resource.h"
#include "../core/mappins.h"
#include "../core/openedchests.h"
#include "../core/farmstats.h"
#include "../core/paths.h"
#include "../core/radarcache.h"
#include "../core/recipes.h"
#include "../core/rules.h"
#include "../core/settings.h"
#include "../core/state.h"
#include "../core/text.h"
#include "../hooks/dx12_hook.h"
#include "../hooks/input.h"
#include "../hooks/xinput_hook.h"
#include "../loot/bonds.h"
#include "../loot/bonds_tab.h"
#include "../loot/engine.h"
#include "../loot/events.h"
#include "../loot/game.h"
#include "../loot/hooks.h"
#include "../loot/mem.h"
#include "../version.h"
#include "crimson_theme.h"
#include "icons.h"
#include "stack_link.h"
#include "storage_link.h"

namespace ml::gui
{
    static ImVec4  g_mapTypePanelRect(0.0f, 0.0f, 0.0f, 0.0f);
    static ImVec4  g_storagePanelRect(0.0f, 0.0f, 0.0f, 0.0f);
    static bool    g_storageResetPending = false;
    static float   g_scale = 1.0f;
    static float   g_baseScale = 1.0f;
    static float   g_userScale = 1.0f;
    static float   g_fontScale = 0.93f;
    static float   g_cardScale = 0.90f;
    static int     g_palette = 0;
    static bool    g_resizeMenu = false;
    static bool    g_repositionCompass = false;
    static bool    g_repositionExitReq = false;
    static bool    g_repositionInit = false;
    static bool    g_repositionDragging = false;
    static bool    g_repositionChanged = false;
    static bool    g_repositionSnappedX = false;
    static float   g_repositionPosX = 0.5f;
    static float   g_repositionPosY = -1.0f;
    static ImVec2  g_repositionDragOffset(0.0f, 0.0f);
    static int     g_rebindTarget = -1; // 0 menu key, 1 toggle key, 2 burst key
    static ImFont* g_fontBody  = nullptr;
    static ImFont* g_fontHead  = nullptr; // serif, for the title, tabs and section names
    static ImFont* g_fontSub   = nullptr; // subtitle / tab hierarchy
    static ImFont* g_fontSmall = nullptr; // badges & keycaps

    // Crimson Desert AAA Dark Fantasy Design System tokens (from ml::ui::Tokens).
    static const ImVec4 kPanel    = ml::ui::Tokens::kElevatedBg;  // rgba(22, 25, 31, 0.92)
    static const ImVec4 kBronze   (0.769f, 0.678f, 0.518f, 0.28f);
    static ImVec4 kGold     = ml::ui::Tokens::kGoldChamp;   // #D8B979
    static ImVec4 kGoldDim  = ml::ui::Tokens::kGoldDim;
    static ImVec4 kCrimson  = ml::ui::Tokens::kCrimsonBase; // #A63232
    static ImVec4 kCrimsonHi= ml::ui::Tokens::kCrimsonHi;   // #C43E3E
    static const ImVec4 kText     = ml::ui::Tokens::kIvoryText;   // #EAE6DC (HDR-safe ivory)
    static ImVec4       kTextDim  = ml::ui::Tokens::kMutedText;   // #ADA89F (synced subtly with active palette)
    static const ImVec4 kGood     = ml::ui::Tokens::kSageGood;    // #5E9C76
    static const ImVec4 kGoodText = ml::ui::Tokens::kSageText;    // #9CE0B4 (text on green badges)
    static const ImVec4 kDanger   = ml::ui::Tokens::kDangerText;  // #E86868 (>= 5.8:1 textual alert/error)
    static const ImVec4 kWarn     = ml::ui::Tokens::kAmberWarn;   // #D49A4A
    static const ImVec4 kMuted    = ml::ui::Tokens::kMutedText;
    static ImVec4 Accent(float a = 1.0f) { return ImVec4(kCrimsonHi.x, kCrimsonHi.y, kCrimsonHi.z, a); }

    static bool IsPtLang()
    {
        const char* lang = Text::Language();
        return lang && _strnicmp(lang, "pt", 2) == 0;
    }

    static const char* FriendlyTagNameCStr(const char* raw, char* fallbackBuf, size_t fallbackSz)
    {
        if (!raw || !raw[0]) return "";
        char keyBuf[64];
        const size_t rawLen = std::strlen(raw);
        if (rawLen < sizeof keyBuf)
        {
            for (size_t i = 0; i < rawLen; ++i)
                keyBuf[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(raw[i])));
            keyBuf[rawLen] = '\0';
            struct TagPair { const char* key; const char* pt; const char* en; };
            static constexpr TagPair kMap[] = {
                { "abyss-gear", "Equipamento do Abismo", "Abyss Gear" },
                { "abyss-gear-box", "Caixa do Abismo", "Abyss Gear Box" },
                { "abyss-item", "Item do Abismo", "Abyss Item" },
                { "accessory", "Acess\xC3\xB3rio", "Accessory" },
                { "alchemy-material", "Material de alquimia", "Alchemy Material" },
                { "ammo", "Muni\xC3\xA7\xC3\xA3o", "Ammo" },
                { "ammo-bundle", "Pacote de muni\xC3\xA7\xC3\xA3o", "Ammo Bundle" },
                { "amphibian", "Anf\xC3\xAD" "bio", "Amphibian" },
                { "animal", "Animal", "Animal" },
                { "armor", "Armadura", "Armor" },
                { "arrow", "Flecha", "Arrow" },
                { "artifact", "Artefato", "Artifact" },
                { "bag", "Bolsa", "Bag" },
                { "bait", "Isca", "Bait" },
                { "body-armor", "Armadura", "Body Armor" },
                { "bone", "Osso", "Bone" },
                { "book", "Livro", "Book" },
                { "boots", "Botas", "Boots" },
                { "bounty-notice", "Aviso de recompensa", "Bounty Notice" },
                { "bullet", "Proj\xC3\xA9til", "Bullet" },
                { "cannonball", "Bala de canh\xC3\xA3o", "Cannonball" },
                { "catalyst", "Catalisador", "Catalyst" },
                { "chest", "Ba\xC3\xBA", "Chest" },
                { "cloak", "Manto", "Cloak" },
                { "cooking-basic", "Ingrediente b\xC3\xA1sico", "Basic Ingredient" },
                { "cooking-facility", "Fogueira / Cozinha", "Campfire / Kitchen" },
                { "container", "Recipiente", "Container" },
                { "crafting-material", "Material de fabrica\xC3\xA7\xC3\xA3o", "Crafting Material" },
                { "currency", "Moeda", "Currency" },
                { "damaged-gear", "Equipamento danificado", "Damaged Gear" },
                { "decoration", "Decora\xC3\xA7\xC3\xA3o", "Decoration" },
                { "dev", "Desenvolvimento", "Development" },
                { "document", "Documento", "Document" },
                { "drink", "Bebida", "Drink" },
                { "dye", "Tinta", "Dye" },
                { "earring", "Brinco", "Earring" },
                { "elixir", "Elixir", "Elixir" },
                { "explosive", "Explosivo", "Explosive" },
                { "eyewear", "Visor", "Eyewear" },
                { "fabric", "Tecido", "Fabric" },
                { "field-cooked", "Comida de acampamento", "Field-Cooked Food" },
                { "fish", "Peixe", "Fish" },
                { "flower-pot", "Vaso de flor", "Flower Pot" },
                { "food", "Comida", "Food" },
                { "fruit", "Fruta", "Fruit" },
                { "furniture", "M\xC3\xB3vel", "Furniture" },
                { "gimmick", "Mecanismo", "Gimmick" },
                { "gloves", "Luvas", "Gloves" },
                { "goods", "Mercadoria", "Goods" },
                { "grain", "Gr\xC3\xA3o", "Grain" },
                { "helm", "Elmo", "Helm" },
                { "herb", "Erva", "Herb" },
                { "hide", "Couro", "Hide" },
                { "honey", "Mel", "Honey" },
                { "household", "Utens\xC3\xADlio", "Household Item" },
                { "ingredient", "Ingrediente", "Ingredient" },
                { "insect", "Inseto", "Insect" },
                { "jewel", "Gema", "Jewel" },
                { "keepsake", "Rel\xC3\xADquia", "Keepsake" },
                { "key", "Chave", "Key" },
                { "key-item", "Item-chave", "Key Item" },
                { "kuku-core", "N\xC3\xBA" "cleo Kuku", "Kuku Core" },
                { "kuku-currency", "Moeda Kuku", "Kuku Currency" },
                { "kuku-pot", "Pote Kuku", "Kuku Pot" },
                { "kuku-pot-item", "Item de pote Kuku", "Kuku Pot Item" },
                { "kuku-power-core", "N\xC3\xBA" "cleo de energia Kuku", "Kuku Power Core" },
                { "lamp", "Lumin\xC3\xA1ria", "Lamp" },
                { "legendary-animal-report", "Relat\xC3\xB3rio de animal lend\xC3\xA1rio", "Legendary Animal Report" },
                { "light", "Luz", "Light" },
                { "magic-bullet", "Proj\xC3\xA9til m\xC3\xA1gico", "Magic Bullet" },
                { "mask", "M\xC3\xA1scara", "Mask" },
                { "meat", "Carne", "Meat" },
                { "mount-feed", "Ra\xC3\xA7\xC3\xA3o de montaria", "Mount Feed" },
                { "mount-gear", "Equipamento de montaria", "Mount Gear" },
                { "mount-utility", "Utilit\xC3\xA1rio de montaria", "Mount Utility" },
                { "necklace", "Colar", "Necklace" },
                { "no-sell", "Invend\xC3\xA1vel", "Unsellable" },
                { "nosell", "Invend\xC3\xA1vel", "Unsellable" },
                { "note", "Nota", "Note" },
                { "ore", "Min\xC3\xA9rio", "Ore" },
                { "ornament", "Ornamento", "Ornament" },
                { "painting", "Pintura", "Painting" },
                { "pet-gear", "Equipamento de mascote", "Pet Gear" },
                { "poster", "Cartaz", "Poster" },
                { "potion", "Po\xC3\xA7\xC3\xA3o", "Potion" },
                { "quest", "Miss\xC3\xA3o", "Quest" },
                { "quest-item", "Item de miss\xC3\xA3o", "Quest Item" },
                { "recipe", "Receita", "Recipe" },
                { "recipe-abyss-gear", "Receita do Abismo", "Abyss Gear Recipe" },
                { "recipe-armor", "Receita de armadura", "Armor Recipe" },
                { "recipe-book", "Livro de receita", "Recipe Book" },
                { "recipe-food", "Receita de comida", "Food Recipe" },
                { "recipe-furniture", "Receita de m\xC3\xB3vel", "Furniture Recipe" },
                { "recipe-potion", "Receita de po\xC3\xA7\xC3\xA3o", "Potion Recipe" },
                { "recipe-vehicle", "Receita de ve\xC3\xAD" "culo", "Vehicle Recipe" },
                { "ring", "Anel", "Ring" },
                { "sealed-artifact", "Artefato selado", "Sealed Artifact" },
                { "seafood", "Frutos do mar", "Seafood" },
                { "seed", "Semente", "Seed" },
                { "shield", "Escudo", "Shield" },
                { "skill-book", "Livro de habilidade", "Skill Book" },
                { "skill-poster", "Cartaz de habilidade", "Skill Poster" },
                { "stat-boost", "Melhoria de atributo", "Stat Boost" },
                { "stone", "Pedra", "Stone" },
                { "storage", "Armazenamento", "Storage" },
                { "store-food", "Comida de loja", "Store Food" },
                { "tool", "Ferramenta", "Tool" },
                { "trade-good", "Mercadoria", "Trade Good" },
                { "treasure", "Tesouro", "Treasure" },
                { "treasure-map", "Mapa do tesouro", "Treasure Map" },
                { "vegetable", "Vegetal", "Vegetable" },
                { "vehicle-part", "Pe\xC3\xA7\x61 de ve\xC3\xAD" "culo", "Vehicle Part" },
                { "weapon", "Arma", "Weapon" },
                { "wood", "Madeira", "Wood" }
            };
            static const std::unordered_map<std::string_view, const TagPair*> kLookup = []() {
                std::unordered_map<std::string_view, const TagPair*> m;
                m.reserve(sizeof(kMap) / sizeof(kMap[0]));
                for (const auto& kv : kMap) m.emplace(kv.key, &kv);
                return m;
            }();
            const auto it = kLookup.find(std::string_view(keyBuf, rawLen));
            if (it != kLookup.end()) return TR(it->second->en);
        }
        if (!fallbackBuf || fallbackSz == 0) return raw;
        const size_t n = std::min(rawLen, fallbackSz - 1);
        for (size_t i = 0; i < n; ++i)
        {
            char ch = raw[i];
            if (ch == '-' || ch == '_') ch = ' ';
            fallbackBuf[i] = ch;
        }
        fallbackBuf[n] = '\0';
        if (n > 0) fallbackBuf[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(fallbackBuf[0])));
        return fallbackBuf;
    }

    static std::string FriendlyTagName(const std::string& raw)
    {
        if (raw.empty()) return {};
        char buf[64];
        return FriendlyTagNameCStr(raw.c_str(), buf, sizeof buf);
    }

    static std::string FormatFriendlyTags(const std::string& rawTags)
    {
        std::string out;
        std::vector<std::string> seen;
        size_t i = 0;
        while (i < rawTags.size())
        {
            while (i < rawTags.size() && (rawTags[i] == ' ' || rawTags[i] == ',' || rawTags[i] == ';')) ++i;
            if (i >= rawTags.size()) break;
            size_t j = i;
            while (j < rawTags.size() && rawTags[j] != ' ' && rawTags[j] != ',' && rawTags[j] != ';') ++j;
            const std::string friendly = FriendlyTagName(rawTags.substr(i, j - i));
            if (!friendly.empty() && std::find(seen.begin(), seen.end(), friendly) == seen.end())
            {
                seen.push_back(friendly);
                if (!out.empty()) out += " \xC2\xB7 ";
                out += friendly;
            }
            i = j;
        }
        return out;
    }

    static void FormatThousandsPtBrBuf(long long absVal, char* out, size_t outSz)
    {
        if (!out || outSz == 0) return;
        char raw[32];
        const int rawLen = snprintf(raw, sizeof raw, "%lld", absVal < 0 ? -absVal : absVal);
        if (rawLen <= 0) { out[0] = '\0'; return; }
        char rev[48];
        int ri = 0, count = 0;
        const char sep = IsPtLang() ? '.' : ',';
        for (int i = rawLen - 1; i >= 0 && ri + 1 < static_cast<int>(sizeof rev); --i)
        {
            if (count > 0 && (count % 3) == 0 && ri + 1 < static_cast<int>(sizeof rev))
                rev[ri++] = sep;
            rev[ri++] = raw[i];
            ++count;
        }
        const int outLen = std::min(ri, static_cast<int>(outSz) - 1);
        for (int i = 0; i < outLen; ++i)
            out[i] = rev[ri - 1 - i];
        out[outLen] = '\0';
    }

    static void FormatReadableCopper(long long copper, char* out, size_t outSz, bool signedVal = true, bool withProfitPrefix = false)
    {
        if (!out || outSz == 0) return;
        const long long absC = copper < 0 ? -copper : copper;
        const char* pfx = withProfitPrefix ? TR("Profit") : "";
        if (absC >= 100)
        {
            const long long silver = copper / 100;
            const long long absS = silver < 0 ? -silver : silver;
            const char* sign = (silver < 0) ? "-" : ((signedVal && silver > 0) ? "+" : "");
            char num[48];
            FormatThousandsPtBrBuf(absS, num, sizeof num);
            if (withProfitPrefix)
                snprintf(out, outSz, "%s: %s%s %s", pfx, sign, num, TR("silver"));
            else
                snprintf(out, outSz, "%s%s %s", sign, num, TR("silver"));
        }
        else
        {
            const char* sign = (copper < 0) ? "-" : ((signedVal && copper > 0) ? "+" : "");
            if (withProfitPrefix)
                snprintf(out, outSz, "%s: %s%lld %s", pfx, sign, absC, TR("copper"));
            else
                snprintf(out, outSz, "%s%lld %s", sign, absC, TR("copper"));
        }
    }

    // Chamfered dark-fantasy button helper so text breathes without generic pill rounding.
    static bool PrettyButton(const char* label, bool active = false, const ImVec4* customFill = nullptr,
                             float padX = 12.0f, float padY = 6.0f, float rounding = 5.0f,
                             const ImVec4* customBorder = nullptr, const ImVec4* customHover = nullptr,
                             float fixedW = 0.0f)
    {
        const ImVec4 activeFill(kCrimson.x * 0.88f, kCrimson.y * 0.88f, kCrimson.z * 0.88f, kCrimson.w);
        const ImVec4 fill = customFill ? *customFill : (active ? activeFill : ImVec4(0.086f, 0.098f, 0.122f, 0.92f));
        const ImVec4 hov  = customHover ? *customHover
            : (customFill
                ? ImVec4(std::min(1.0f, fill.x + 0.07f), std::min(1.0f, fill.y + 0.07f), std::min(1.0f, fill.z + 0.07f), fill.w)
                : (active ? kCrimson : ImVec4(kGold.x, kGold.y, kGold.z, 0.20f)));
        const ImVec4 act  = customFill
            ? ImVec4(std::max(0.0f, fill.x - 0.06f), std::max(0.0f, fill.y - 0.045f), std::max(0.0f, fill.z - 0.035f), fill.w)
            : (active ? kCrimson : ImVec4(kGold.x, kGold.y, kGold.z, 0.30f));
        const ImVec4 rim  = customBorder ? *customBorder : (active ? kCrimsonHi : ml::ui::Tokens::kHairlineHi);
        const float r = std::min(rounding, 5.0f);

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(padX * g_scale, padY * g_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, r * g_scale);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, (active || customBorder) ? (1.0f * g_scale) : 0.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, fill);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hov);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, act);
        ImGui::PushStyleColor(ImGuiCol_Border, rim);
        const bool pressed = ImGui::Button(label, ImVec2(fixedW > 0.0f ? fixedW : 0.0f, 0.0f));
        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar(3);
        return pressed;
    }

    // A compact sans-serif section heading with a quiet neutral divider.
    static void Section(const char* label)
    {
        ImGui::Dummy(ImVec2(0, 4 * g_scale));
        ImGui::PushFont(g_fontSub);
        ImGui::TextColored(kText, "%s", label);
        ImGui::PopFont();
        ml::ui::Widgets::GradientDivider(g_scale, 3.0f);
    }

    // Match the collection total in the top bar for the most prominent
    // collection navigation headings.
    static void CollectionSection(const char* label)
    {
        ImGui::Dummy(ImVec2(0, 4 * g_scale));
        ImGui::PushFont(g_fontHead);
        ImGui::TextColored(kGold, "%s", label);
        ImGui::PopFont();
        ml::ui::Widgets::GradientDivider(g_scale, 3.0f);
    }

    static const char* FitCardLabelBuf(ImFont* font, float size, const char* text, float maxWidth,
                                       char* outBuf, size_t outSz, bool* outTruncated = nullptr)
    {
        if (outTruncated) *outTruncated = false;
        if (!outBuf || outSz == 0) return "";
        outBuf[0] = '\0';
        if (!text || !text[0]) return outBuf;
        const size_t len = std::strlen(text);
        auto copyBounded = [&](const char* src, size_t n) {
            const size_t cpy = std::min(n, outSz - 1);
            std::memcpy(outBuf, src, cpy);
            outBuf[cpy] = '\0';
        };
        if (!font || maxWidth <= 0.0f || font->CalcTextSizeA(size, FLT_MAX, 0.0f, text, text + len).x <= maxWidth)
        {
            copyBounded(text, len);
            return outBuf;
        }
        static constexpr const char kEllipsis[] = "\xE2\x80\xA6";
        static constexpr size_t kEllipsisLen = 3;
        if (outSz <= kEllipsisLen) return outBuf;
        size_t cut = std::min(len, outSz - 1 - kEllipsisLen);
        std::memcpy(outBuf, text, cut);
        while (cut > 0)
        {
            --cut;
            while (cut > 0 && (static_cast<unsigned char>(outBuf[cut]) & 0xC0) == 0x80) --cut;
            std::memcpy(outBuf + cut, kEllipsis, kEllipsisLen);
            outBuf[cut + kEllipsisLen] = '\0';
            if (font->CalcTextSizeA(size, FLT_MAX, 0.0f, outBuf, outBuf + cut + kEllipsisLen).x <= maxWidth)
            {
                if (outTruncated) *outTruncated = true;
                return outBuf;
            }
        }
        if (font->CalcTextSizeA(size, FLT_MAX, 0.0f, kEllipsis, kEllipsis + kEllipsisLen).x <= maxWidth)
        {
            std::memcpy(outBuf, kEllipsis, kEllipsisLen);
            outBuf[kEllipsisLen] = '\0';
        }
        else
        {
            outBuf[0] = '\0';
        }
        if (outTruncated) *outTruncated = true;
        return outBuf;
    }

    static std::string FitCardLabel(ImFont* font, float size, const std::string& text, float maxWidth)
    {
        char buf[512];
        return FitCardLabelBuf(font, size, text.c_str(), maxWidth, buf, sizeof buf);
    }

    static void SplitCardLabelTwoLinesBuf(ImFont* font, float size, const char* text, float maxWidth,
                                          char* out1, size_t out1Sz, char* out2, size_t out2Sz)
    {
        if (out1 && out1Sz > 0) out1[0] = '\0';
        if (out2 && out2Sz > 0) out2[0] = '\0';
        if (!font || !text || !text[0] || maxWidth <= 0.0f) return;
        const size_t len = std::strlen(text);
        auto copyBounded = [](char* dst, size_t dstSz, const char* src, size_t n) {
            if (!dst || dstSz == 0) return;
            const size_t cpy = std::min(n, dstSz - 1);
            std::memcpy(dst, src, cpy);
            dst[cpy] = '\0';
        };
        if (font->CalcTextSizeA(size, FLT_MAX, 0.0f, text, text + len).x <= maxWidth)
        {
            copyBounded(out1, out1Sz, text, len);
            return;
        }
        size_t bestSpace = std::string::npos;
        for (size_t i = 0; i < len; ++i)
        {
            if (text[i] == ' ')
            {
                if (font->CalcTextSizeA(size, FLT_MAX, 0.0f, text, text + i).x <= maxWidth)
                    bestSpace = i;
                else
                    break;
            }
        }
        size_t remStart = 0;
        if (bestSpace != std::string::npos && bestSpace > 0)
        {
            copyBounded(out1, out1Sz, text, bestSpace);
            remStart = bestSpace + 1;
            while (remStart < len && text[remStart] == ' ') ++remStart;
        }
        else
        {
            size_t cut = len;
            while (cut > 0)
            {
                size_t prev = cut - 1;
                while (prev > 0 && (static_cast<unsigned char>(text[prev]) & 0xC0) == 0x80) --prev;
                cut = prev;
                if (font->CalcTextSizeA(size, FLT_MAX, 0.0f, text, text + cut).x <= maxWidth)
                    break;
            }
            copyBounded(out1, out1Sz, text, cut);
            remStart = cut;
        }
        if (remStart < len)
            FitCardLabelBuf(font, size, text + remStart, maxWidth, out2, out2Sz);
    }

    static ImU32 ScaleColorAlpha(ImU32 col, float alpha)
    {
        const float a = std::clamp(alpha, 0.0f, 1.0f);
        const unsigned int origA = (col >> IM_COL32_A_SHIFT) & 0xFFu;
        const unsigned int newA = static_cast<unsigned int>(std::lround(static_cast<float>(origA) * a));
        return (col & ~(0xFFu << IM_COL32_A_SHIFT)) | (newA << IM_COL32_A_SHIFT);
    }

    static ImU32 Vec4AlphaU32(const ImVec4& col, float alpha)
    {
        return ImGui::ColorConvertFloat4ToU32(ImVec4(col.x, col.y, col.z, col.w * std::clamp(alpha, 0.0f, 1.0f)));
    }

    static void AddTextShadowed(ImDrawList* dl, ImFont* font, float fontSize, ImVec2 pos, ImU32 col,
                                const char* text, const char* textEnd = nullptr, float wrapWidth = 0.0f)
    {
        if (!dl || !text || !text[0] || text == textEnd) return;
        const unsigned int colAlpha = (col >> IM_COL32_A_SHIFT) & 0xFFu;
        if (colAlpha == 0) return;
        const unsigned int shadowAlpha = (200u * colAlpha) / 255u;
        const float off = 1.0f * g_scale;
        const float resolvedSize = (fontSize > 0.0f) ? fontSize : (font ? font->FontSize : 0.0f);
        dl->AddText(font, resolvedSize, ImVec2(pos.x + off, pos.y + off),
                    IM_COL32(0, 0, 0, shadowAlpha), text, textEnd, wrapWidth);
        dl->AddText(font, resolvedSize, pos, col, text, textEnd, wrapWidth);
    }

    // ImGui builds one atlas holding a fixed set of characters and draws
    // anything outside it as the face's fallback glyph. That fallback is the
    // question mark 1.3.0 showed for every line of the Chinese translation.
    // Two things were missing and either alone was enough: the range was never
    // widened past the Latin default, and Segoe UI carries no Chinese glyph to
    // widen it with.
    //
    // Rather than ask for a language's whole block, which for Chinese is some
    // twenty thousand characters and an atlas to match, ask for exactly the
    // characters the loaded translation uses. The file is already in memory, a
    // menu spends a few hundred characters of it, and the same code covers a
    // language nobody has contributed yet.
    static ImVector<ImWchar> g_glyphRanges;   // ImGui keeps the pointer until it builds
    static bool              g_fontsDirty = false;

    static void AddGlyphText(const char* s, void* builder)
    {
        static_cast<ImFontGlyphRangesBuilder*>(builder)->AddText(s);
    }

    static void BuildGlyphRanges()
    {
        ImFontGlyphRangesBuilder b;
        b.AddRanges(ImGui::GetIO().Fonts->GetGlyphRangesDefault());
        // Ensure UI punctuation & directional symbols never render as '?'
        static const ImWchar kExtraChars[] = { 0x00B7, 0x2013, 0x2014, 0x2022, 0x2026, 0x2190, 0x2192, 0x25C6, 0x2713, 0 };
        b.AddRanges(kExtraChars);
        // The language list is drawn whatever is loaded, English included,
        // so its names belong in the atlas even when no translation is on.
        int n = 0;
        if (const Text::Lang* langs = Text::BuiltIn(n))
            for (int i = 0; i < n; ++i) b.AddText(langs[i].name);
        Text::ForEachTranslation(&AddGlyphText, &b);
        g_glyphRanges.clear();
        b.BuildRanges(&g_glyphRanges);
    }

    static std::string FontsDir()
    {
        char win[MAX_PATH] = {};
        GetWindowsDirectoryA(win, MAX_PATH);
        return std::string(win) + "\\Fonts\\";
    }

    // Every font load goes through here so a file that is not there is never
    // handed to ImGui. AddFontFromFileTTF reports a missing file as a user
    // error, and since 1.91.5 that error path tries to draw a tooltip, which
    // means Begin() before the first frame and a null window read. On Windows
    // segoeui.ttf always exists so it never showed; under Proton the prefix's
    // Fonts folder has none of Microsoft's faces and the game died on the
    // first frame with the menu renderer on (issue #15).
    static ImFont* LoadFont(const std::string& path, float px, const ImFontConfig* cfg, const ImWchar* ranges)
    {
        const DWORD attr = GetFileAttributesA(path.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY)) return nullptr;
        return ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(), px, cfg, ranges);
    }

    static ImFont* LoadBundledFont(const wchar_t* relFile, int resId, float px, const ImFontConfig* cfg, const ImWchar* ranges)
    {
        if (ImFont* f = LoadFont(Paths::FileUtf8(relFile), px, cfg, ranges))
            return f;
        HMODULE mod = Paths::Module();
        if (!mod || !resId) return nullptr;
        HRSRC hRes = FindResourceW(mod, MAKEINTRESOURCEW(resId), MAKEINTRESOURCEW(10)); // RT_RCDATA
        if (!hRes) return nullptr;
        const DWORD sz = SizeofResource(mod, hRes);
        if (!sz) return nullptr;
        HGLOBAL hMem = LoadResource(mod, hRes);
        if (!hMem) return nullptr;
        void* data = LockResource(hMem);
        if (!data) return nullptr;
        ImFontConfig memCfg = cfg ? *cfg : ImFontConfig();
        memCfg.FontDataOwnedByAtlas = false;
        return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data, static_cast<int>(sz), px, &memCfg, ranges);
    }

    // Merged into the face just added, so Latin keeps the font the menu was
    // drawn around and only what that font cannot supply comes from here.
    // The atlas asks for exactly the characters in use, and a merged face
    // supplies only those it has that no earlier face had, so several can
    // be merged cheaply. Four groups, the first face of each that loads:
    // the script of the loaded language first, so Japanese kanji come from a
    // Japanese face rather than the Chinese forms Microsoft YaHei draws;
    // then Hangul, Thai and Chinese, which the language list needs in
    // every build (Yu Gothic has no glyph for the simplified character in
    // the Simplified Chinese entry's name, so a Chinese face follows the
    // Japanese one); then a face for whatever Segoe UI or Georgia lacks,
    // such as Vietnamese in the serif. Ordered within a group by what suits the
    // language first and what a Windows install is likely to hold second.
    // Oversampling off: a CJK glyph is large, and sampling it twice over
    // spends atlas room for nothing at this size.
    static void MergeFallback(const std::string& fonts, float px)
    {
        static const char* kTraditional[] = { "msjh.ttc", "msyh.ttc", "mingliu.ttc", "simsun.ttc", nullptr };
        static const char* kJapanese[]    = { "meiryo.ttc", "YuGothM.ttc", "msgothic.ttc", "msyh.ttc", nullptr };
        static const char* kKorean[]      = { "malgun.ttf", "msyh.ttc", nullptr };
        static const char* kRest[]        = { "msyh.ttc", "msjh.ttc", "simsun.ttc", "malgun.ttf", "msgothic.ttc", nullptr };
        static const char* kHangul[]      = { "malgun.ttf", nullptr };
        static const char* kThai[]        = { "leelawui.ttf", "leelawad.ttf", "tahoma.ttf", nullptr };
        static const char* kChinese[]     = { "msyh.ttc", "msjh.ttc", "simsun.ttc", nullptr };
        static const char* kLatinRest[]   = { "tahoma.ttf", "arial.ttf", nullptr };

        const char* lang = Text::Language();
        const char** script = kRest;
        if      (_stricmp(lang, "zh-tw") == 0) script = kTraditional;
        else if (_stricmp(lang, "ja") == 0)    script = kJapanese;
        else if (_stricmp(lang, "ko") == 0)    script = kKorean;

        const char** groups[] = { script, kHangul, kThai, kChinese, kLatinRest };
        const char*  merged[5] = {};
        int n = 0;
        for (const char** g : groups)
        {
            for (const char** f = g; *f; ++f)
            {
                bool again = false;   // a face one group already merged has nothing left to give
                for (int i = 0; i < n; ++i) if (_stricmp(merged[i], *f) == 0) again = true;
                if (again) break;
                ImFontConfig cfg;
                cfg.MergeMode   = true;
                cfg.OversampleH = 1;
                cfg.OversampleV = 1;
                if (LoadFont(fonts + *f, px, &cfg, g_glyphRanges.Data)) { merged[n++] = *f; break; }
            }
        }
        if (!n) LOG_ERR("No font carrying the non-Latin glyphs found in %s; that text draws as question marks.", fonts.c_str());
    }

    static void BuildFonts()
    {
        ImGuiIO& io = ImGui::GetIO();
        io.Fonts->Clear();   // drops the old ImFont objects; both handles are reassigned below
        BuildGlyphRanges();
        const std::string fonts = FontsDir();

        // Typographic hierarchy: Body 18px (Noto Sans), Sub 19.5px (Noto Sans),
        // Head 25px (Adelon), Small/Badges 15px (Noto Sans) â€” all scaled with g_scale.
        const float bodyPx = 21.5f * g_scale * g_fontScale;
        g_fontBody = LoadBundledFont(L"fonts\\notosans_regular.ttf", IDR_FONT_NOTOSANS_REGULAR, bodyPx, nullptr, g_glyphRanges.Data);
        if (!g_fontBody)
        {
            static const char* kBody[] = { "segoeui.ttf", "tahoma.ttf", "arial.ttf" };
            for (const char* f : kBody)
            {
                g_fontBody = LoadFont(fonts + f, bodyPx, nullptr, g_glyphRanges.Data);
                if (g_fontBody) break;
            }
        }
        if (!g_fontBody)
        {
            LOG("Menu font: none of Noto Sans, Segoe UI, Tahoma or Arial found; using the built-in face.");
            ImFontConfig d; d.SizePixels = bodyPx; g_fontBody = io.Fonts->AddFontDefault(&d);
        }
        MergeFallback(fonts, bodyPx);

        const float smallPx = 18.5f * g_scale * g_fontScale;
        g_fontSmall = LoadBundledFont(L"fonts\\notosans_regular.ttf", IDR_FONT_NOTOSANS_REGULAR, smallPx, nullptr, g_glyphRanges.Data);
        if (g_fontSmall) MergeFallback(fonts, smallPx);
        else             g_fontSmall = g_fontBody;

        const float subPx = 23.0f * g_scale * g_fontScale;
        struct BundledCandidate { const wchar_t* rel; int resId; };
        const BundledCandidate subBundled[] = {
            { L"fonts\\notosans_regular.ttf", IDR_FONT_NOTOSANS_REGULAR },
            { L"fonts\\spectral-medium.ttf",  IDR_FONT_SPECTRAL_MEDIUM  },
            { L"fonts\\adelon.ttf",           IDR_FONT_ADELON           },
            { L"fonts\\notoserif.ttf",        IDR_FONT_NOTOSERIF        },
        };
        g_fontSub = nullptr;
        for (const auto& c : subBundled)
        {
            g_fontSub = LoadBundledFont(c.rel, c.resId, subPx, nullptr, g_glyphRanges.Data);
            if (g_fontSub) break;
        }
        if (!g_fontSub) g_fontSub = LoadFont(fonts + "georgia.ttf", subPx, nullptr, g_glyphRanges.Data);
        if (g_fontSub) MergeFallback(fonts, subPx);
        else           g_fontSub = g_fontBody;

        const float headPx = 29.0f * g_scale * g_fontScale;
        const BundledCandidate headBundled[] = {
            { L"fonts\\adelon.ttf",          IDR_FONT_ADELON          },
            { L"fonts\\spectral-medium.ttf", IDR_FONT_SPECTRAL_MEDIUM },
            { L"fonts\\notoserif.ttf",       IDR_FONT_NOTOSERIF       },
        };
        g_fontHead = nullptr;
        for (const auto& c : headBundled)
        {
            g_fontHead = LoadBundledFont(c.rel, c.resId, headPx, nullptr, g_glyphRanges.Data);
            if (g_fontHead) break;
        }
        if (!g_fontHead)
        {
            const std::string headFallback[] = {
                fonts + "georgia.ttf",
                fonts + "constan.ttf",
                fonts + "cambria.ttc"
            };
            for (const std::string& fp : headFallback)
            {
                g_fontHead = LoadFont(fp, headPx, nullptr, g_glyphRanges.Data);
                if (g_fontHead) break;
            }
        }
        if (g_fontHead) MergeFallback(fonts, headPx);
        else            g_fontHead = g_fontBody;

        io.FontDefault = g_fontBody;
        g_fontsDirty = false;
    }

    bool FontsNeedRebuild() { return g_fontsDirty; }
    void RebuildFonts()     { BuildFonts(); }

    static void SyncMenuPaletteTokens(int palette)
    {
        g_palette = std::clamp(palette, 0, 5);
        const ml::ui::PaletteColors pal = ml::ui::GetPaletteColors(g_palette);
        kGold = pal.gold;
        kGoldDim = pal.goldDim;
        kCrimson = pal.crimson;
        kCrimsonHi = pal.crimsonHi;
        const ImVec4 baseDim = ml::ui::Tokens::kMutedText;
        kTextDim = ImVec4(
            baseDim.x * 0.90f + pal.gold.x * 0.10f,
            baseDim.y * 0.90f + pal.gold.y * 0.10f,
            baseDim.z * 0.90f + pal.gold.z * 0.10f,
            1.00f);
    }

    static void ApplyUserAppearance(float scale, int palette, bool rebuildFonts,
                                    float fontScale = -1.0f, float cardScale = -1.0f)
    {
        const float nextUserScale = std::clamp(scale, 0.80f, 1.25f);
        const float nextScale = std::clamp(g_baseScale * nextUserScale, 0.8f, 3.0f);
        const bool scaleChanged = std::fabs(nextScale - g_scale) > 0.001f;
        const float nextFontScale = (fontScale > 0.0f) ? std::clamp(fontScale, 0.93f, 1.13f) : g_fontScale;
        const bool fontScaleChanged = std::fabs(nextFontScale - g_fontScale) > 0.001f;
        if (cardScale > 0.0f) g_cardScale = std::clamp(cardScale, 0.90f, 1.10f);
        const int nextPalette = std::clamp(palette, 0, 5);
        const bool paletteChanged = nextPalette != g_palette;
        g_userScale = nextUserScale;
        g_scale = nextScale;
        g_fontScale = nextFontScale;
        if (scaleChanged) g_resizeMenu = true;
        if (paletteChanged) SyncMenuPaletteTokens(nextPalette);
        ml::ui::ApplyCrimsonTheme(g_scale, g_palette);
        if ((scaleChanged || fontScaleChanged) && rebuildFonts) g_fontsDirty = true;
    }

    void InitStyle(float scale)
    {
        g_baseScale = std::clamp(scale, 0.8f, 3.0f);
        const RadarOptions appearance = MapPins::GetOptions();
        g_userScale = std::clamp(appearance.menuScale, 0.80f, 1.25f);
        g_fontScale = std::clamp(appearance.fontScale, 0.93f, 1.13f);
        g_cardScale = std::clamp(appearance.cardScale, 0.90f, 1.10f);
        g_scale = std::clamp(g_baseScale * g_userScale, 0.8f, 3.0f);
        SyncMenuPaletteTokens(appearance.menuPalette);
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        io.IniFilename = nullptr;

        BuildFonts();
        ml::ui::ApplyCrimsonTheme(g_scale, g_palette);

        ImGuiStyle& s = ImGui::GetStyle();
        // ScaleAllSizes truncates MouseCursorScale to a whole number, so a back
        // buffer under 1080 tall (900p, 768p, a 1080p window less its title
        // bar) took the scale below 1 and the cursor scale to 0. The menu's
        // pointer was then drawn zero pixels wide: clicks still landed and
        // nothing showed where (issue #234).
        const float imguiCursor = s.MouseCursorScale;
        if (s.MouseCursorScale < 1.0f) s.MouseCursorScale = 1.0f;
        LOG("[menu] pointer drawn at scale %.2f for a menu scale of %.2f%s", s.MouseCursorScale, g_scale,
            imguiCursor < 1.0f ? "; ImGui had made it 0, raised to 1 so the pointer shows" : "");
    }

    void SetDisplaySize(float width, float height)
    {
        static float s_lastDispW = 0.0f;
        static float s_lastDispH = 0.0f;
        if (width <= 0.0f || height <= 0.0f) return;
        if (std::fabs(width - s_lastDispW) < 0.5f && std::fabs(height - s_lastDispH) < 0.5f) return;
        s_lastDispW = width;
        s_lastDispH = height;

        g_resizeMenu = true;
        const float nextBaseScale = std::clamp(height / 1080.0f, 0.8f, 3.0f);
        if (std::fabs(nextBaseScale - g_baseScale) <= 0.001f) return;

        g_baseScale = nextBaseScale;
        const float nextScale = std::clamp(g_baseScale * g_userScale, 0.8f, 3.0f);
        if (std::fabs(nextScale - g_scale) <= 0.001f) return;

        g_scale = nextScale;
        ml::ui::ApplyCrimsonTheme(g_scale, g_palette);
        ImGuiStyle& s = ImGui::GetStyle();
        if (s.MouseCursorScale < 1.0f) s.MouseCursorScale = 1.0f;
        g_fontsDirty = true;
    }

    // --- toggle -------------------------------------------------------------
    static bool KeyDown(int vk) { return vk > 0 && (GetAsyncKeyState(vk) & 0x8000) != 0; }

    static bool IsPlayableSessionStatus(const loot::Status& s)
    {
        const State& st = State::Get();
        const bool dataReady = st.dataReady.load(std::memory_order_acquire);
        const bool checklistReady = dataReady && !Checklist::Catalog().empty();
        return loot::IsPlayableSessionActive(s, dataReady, checklistReady, GetTickCount());
    }

    static bool IsGameplayHudActive()
    {
        return IsPlayableSessionStatus(loot::GetStatus());
    }

    // True when the game itself is showing a blocking UI overlay (World Map or
    // pause/menu cursor mode) rather than active gameplay.
    static bool IsGameUiBlockingHud(const State& st)
    {
        const ml::game::WorldMapSnapshot gameMap = ml::game::ReadWorldMapSnapshot();
        if (gameMap.known && gameMap.open)
            return true;
        if (!st.menuOpen)
        {
            float cx = 0.0f, cy = 0.0f;
            if (ml::input::CursorOverlayPosition(&cx, &cy))
                return true;
        }
        return false;
    }

    static bool SessionReadyForMenu()
    {
        static ULONGLONG readySince = 0;
        static bool enteredWorld = false;
        const loot::Status s = loot::GetStatus();
        const ULONGLONG now = GetTickCount64();
        const bool inSession = IsPlayableSessionStatus(s);
        if (!inSession)
        {
            readySince = 0;
            enteredWorld = false;
            return false;
        }
        if (enteredWorld)
            return true;

        // Before crossing the portal, world=(0, 1000, 0) and s.listed == 0.
        // Require nearby world objects (s.listed > 0) for 2.5s once per session.
        if (s.listed > 0)
        {
            if (!readySince) readySince = now;
            if (now - readySince >= 2500)
            {
                enteredWorld = true;
                return true;
            }
        }
        else
        {
            readySince = 0;
        }
        return false;
    }

    static void NotifyMenuWaitForPortal()
    {
        State::Get().Notify(TR("Enter through the portal to open CrimsonQoL."), 5000, true);
    }

    static bool MarkNearestChestOpened()
    {
        const loot::Status s = loot::GetStatus();
        if (!s.hasPos)
        {
            State::Get().Notify(TR("Waiting for player coordinates in world..."), 2000);
            return false;
        }
        float bestD2 = 25.0f * 25.0f;
        float bx = s.playerX, by = s.playerY, bz = s.playerZ;
        uint32_t bKey = 0;
        const char* bLabel = TR("Chest");
        bool foundChest = false;
        char labelBuf[64] = "";

        // 1) Check live nearby containers first.
        static loot::Nearby rows[loot::kNearbyRows];
        const int n = (s.started && s.actorManager) ? loot::CopyNearby(rows, loot::kNearbyRows) : 0;
        for (int i = 0; i < n; ++i)
        {
            if (rows[i].pinKind != static_cast<int>(PinKind::Chest)) continue;
            if (OpenedChests::IsOpened(rows[i].x, rows[i].y, rows[i].z)) continue;
            const float dx = rows[i].x - s.playerX, dz = rows[i].z - s.playerZ;
            const float d2 = dx * dx + dz * dz;
            if (d2 <= bestD2)
            {
                bestD2 = d2; bx = rows[i].x; by = rows[i].y; bz = rows[i].z;
                bKey = rows[i].itemKey;
                snprintf(labelBuf, sizeof labelBuf, "%s", rows[i].name[0] ? rows[i].name : TR("Chest"));
                bLabel = labelBuf;
                foundChest = true;
            }
        }
        // 2) Check static chests from spatial cache.
        if (!foundChest)
        {
            RadarCache::HudCache().EnsureLoaded();
            RadarCache::StaticQuery sq{};
            sq.px = s.playerX; sq.pz = s.playerZ; sq.radius = 25.0f;
            sq.categoryMask = (1u << static_cast<int>(ChecklistCat::Count)) - 1u;
            sq.rarityMask = 0x3Fu;
            sq.hideOwned = false;
            sq.hideOpenedChests = true;
            const auto& statics = RadarCache::HudCache().QueryStatic(sq, Checklist::Version(), OpenedChests::Version());
            for (const auto& sn : statics)
            {
                if (!sn.isChest) continue;
                const float dx = sn.x - s.playerX, dz = sn.z - s.playerZ;
                const float d2 = dx * dx + dz * dz;
                if (d2 <= bestD2)
                {
                    bestD2 = d2; bx = sn.x; by = sn.y; bz = sn.z;
                    bKey = sn.key;
                    snprintf(labelBuf, sizeof labelBuf, "%s", sn.name.empty() ? TR("Chest") : sn.name.c_str());
                    bLabel = labelBuf;
                    foundChest = true;
                }
            }
        }
        const bool added = OpenedChests::MarkOpened(bx, by, bz, bKey, bLabel);
        if (added)
        {
            char msg[160];
            snprintf(msg, sizeof msg, TR("Marked chest as opened: %s"), bLabel);
            State::Get().Notify(msg, 2200);
            LOG("[chests] manually marked opened (%s) at %.1f, %.1f, %.1f", bLabel, bx, by, bz);
        }
        else
        {
            State::Get().Notify(TR("Chest already marked as opened nearby."), 1800);
        }
        return added;
    }

    void PollToggle()
    {
        Settings::Poll(); // every frame, even when nothing is drawn
        State& st = State::Get();
        const Config& c = Settings::Get();
        static bool s_keyWas = false, s_escWas = false;

        static bool s_watchWas = false;
        const bool sessionReady = SessionReadyForMenu();
        if (st.menuOpen && !sessionReady)
        {
            st.menuOpen = false;
            st.menuWatch = false;
            st.textCapture = false;
            st.rebindCapture = false;
            g_rebindTarget = -1;
            if (g_repositionCompass) { g_repositionCompass = false; g_repositionExitReq = false; g_repositionDragging = false; g_repositionSnappedX = false; }
        }
        const bool front = State::ForegroundIsOurs();
        // Same rule as the loot hotkeys: a bare key fires only with Ctrl and Alt
        // up, the pad chord always does. See State::HotkeysFree.
        const bool menuPad = hooks::PadChordHeld(c.padMenu);
        const bool key = front && (KeyDown(c.menuKey) || menuPad);
        if (key && !s_keyWas && !st.rebindCapture && (menuPad || State::HotkeysFree(c.menuKey)))
        {
            // Insert: closed -> interactive; watching -> interactive; interactive -> closed.
            if (!st.menuOpen)
            {
                if (sessionReady) { st.menuOpen = true; st.menuWatch = false; }
                else NotifyMenuWaitForPortal();
            }
            else if (st.menuWatch) st.menuWatch = false;
            else { st.menuOpen = false; st.textCapture = false; }
            // The order of a menu open against a swapchain replacement is what
            // a "hotkeys do nothing" report turns on, and nothing recorded it.
            LOG("[menu] key: menu %s", st.menuOpen ? (st.menuWatch ? "watching" : "open") : "closed");
        }
        s_keyWas = key;

        const bool watchPad = hooks::PadChordHeld(c.padWatch);
        const bool watch = front && (KeyDown(c.keyWatch) || watchPad);
        if (watch && !s_watchWas && !st.rebindCapture && !st.textCapture && (watchPad || State::HotkeysFree(c.keyWatch)))
        {
            // Home: closed -> watching; interactive -> watching; watching -> closed.
            if (!st.menuOpen)
            {
                if (sessionReady) { st.menuOpen = true; st.menuWatch = true; }
                else NotifyMenuWaitForPortal();
            }
            else if (!st.menuWatch) st.menuWatch = true;
            else { st.menuOpen = false; st.menuWatch = false; }
            // RevOGUwU, #82. Watch mode wrote nothing anywhere: this branch had
            // no line of its own, and State::Captures() is false while watching,
            // so input::MenuOpened() never runs and "[input] menu opened" never
            // appears either. A player who opens the menu with this key and then
            // reports that it ignores the mouse hands over a log with no trace
            // of the menu at all, which is the report and the log both.
            LOG("[menu] watch key: menu %s", st.menuOpen
                    ? (st.menuWatch ? "watching; it is on screen and the game keeps your clicks" : "open")
                    : "closed");
            // Both of RevOGUwU's logs show the menu on screen for half an hour
            // and never opened with the menu key, so it was this key, and the
            // dim line under the title did not tell them why their clicks went
            // to the game. Say it once where it cannot be missed.
            if (st.menuOpen && st.menuWatch)
            {
                const std::string use = Settings::KeyName(c.menuKey);
                const std::string shut = Settings::KeyName(c.keyWatch);
                char msg[200];
                if (c.keyWatch)
                    snprintf(msg, sizeof msg, TR("CrimsonQoL: menu in watch mode, so the game keeps your mouse. %s to use it, %s to close it."),
                             use.c_str(), shut.c_str());
                else
                    snprintf(msg, sizeof msg, TR("CrimsonQoL: menu in watch mode, so the game keeps your mouse. %s to use it."), use.c_str());
                st.Notify(msg, 5000, true);
            }
        }
        s_watchWas = watch;

        // While the menu has input, Private Storage Master ignores its storage
        // keys, so binding Ctrl+F1 on the Storage tab does not open storage too.
        if (st.Captures())
            if (const psm::Api* api = psm::Get()) api->pauseInput(300);

        const bool esc = front && KeyDown(VK_ESCAPE);
        if (esc && !s_escWas && !st.textCapture && !st.rebindCapture)
        {
            if (g_repositionCompass)
                g_repositionExitReq = true;
            else if (st.Captures())
                st.menuOpen = false;
        }
        s_escWas = esc;

        static bool s_markChestWas = false;
        const bool markChest = front && KeyDown(c.keyMarkChest);
        if (markChest && !s_markChestWas && !st.rebindCapture && !st.textCapture && State::HotkeysFree(c.keyMarkChest))
            MarkNearestChestOpened();
        s_markChestWas = markChest;
    }

    // Equipment classification helpers (shared by WantsDraw, Overview, and Nearby Pop-In)
    static bool IsGearHighlightItem(const Item* it)
    {
        if (!it || it->name.empty() || it->klass == "dev") return false;
        return it->HasTag("weapon") || it->HasTag("armor") || it->HasTag("body-armor") ||
               it->HasTag("helm") || it->HasTag("gloves") || it->HasTag("boots") ||
               it->HasTag("cloak") || it->HasTag("shield");
    }

    static bool IsAcquireCoord(const Checklist::ItemCoord& sc)
    {
        return sc.source != "Ferreiro" && sc.source != "Recuperar";
    }

    static bool IsPopInGearItem(const Item* it)
    {
        if (!it || it->name.empty() || it->klass == "dev") return false;
        if (it->HasTag("ammo") || it->HasTag("ammo-bundle") || it->HasTag("arrow") ||
            it->HasTag("bullet") || it->HasTag("recipe-armor")) return false;

        // Any piece belonging to an armor/gear Set qualifies regardless of tier
        static std::vector<uint32_t> s_setKeys;
        static bool s_setInit = false;
        if (!s_setInit && !Checklist::ItemSets().empty())
        {
            s_setInit = true;
            for (const auto& st : Checklist::ItemSets())
                for (uint32_t pk : st.itemKeys)
                    s_setKeys.push_back(pk);
            std::sort(s_setKeys.begin(), s_setKeys.end());
            s_setKeys.erase(std::unique(s_setKeys.begin(), s_setKeys.end()), s_setKeys.end());
        }
        if (std::binary_search(s_setKeys.begin(), s_setKeys.end(), it->key)) return true;

        // Otherwise only Tier 3 or higher Weapons, Armor, Accessories and Shields
        if (it->tier < 3) return false;
        return IsGearHighlightItem(it) ||
               it->HasTag("accessory") || it->HasTag("earring") || it->HasTag("necklace") ||
               it->HasTag("ring") || it->HasTag("eyewear") || it->HasTag("mask") ||
               it->HasTag("abyss-equipment");
    }

    struct PopInItem
    {
        uint32_t key;
        float    dist;
        float    dx, dz;
        bool     missing;
    };

    struct PopInFrameState
    {
        std::vector<PopInItem> items;
        bool      active       = false;
        bool      wasHovered   = false;
        float     fadeAlpha    = 1.0f;
        float     timeFrac     = 1.0f;
    };
    static PopInFrameState s_popState;

    static void RefreshPopInState()
    {
        constexpr ULONGLONG kPopDurationMs = 20000;  // 20 seconds visible
        constexpr ULONGLONG kPopCooldownMs = 180000; // never repeat the same item within 3 minutes
        static std::vector<uint32_t> s_popStableKeys;
        static std::unordered_map<uint32_t, ULONGLONG> s_popItemLastShown;
        static ULONGLONG s_popShownAt = 0;

        const loot::Status s = loot::GetStatus();
        const ULONGLONG now = GetTickCount64();
        auto stampKey = [&](uint32_t k) {
            if (k) s_popItemLastShown[k] = now;
        };
        auto isCoolingDown = [&](uint32_t k) -> bool {
            const auto it = s_popItemLastShown.find(k);
            return it != s_popItemLastShown.end() && (now - it->second) < kPopCooldownMs;
        };

        if (!s.started || !s.actorManager || !s.hasPos)
        {
            if (s_popState.active)
                for (uint32_t pk : s_popStableKeys) stampKey(pk);
            s_popStableKeys.clear();
            s_popState.active = false;
            s_popState.items.clear();
            return;
        }

        static loot::Nearby nearRows[loot::kNearbyRows];
        const int nearN = loot::CopyNearby(nearRows, loot::kNearbyRows);
        std::vector<PopInItem> allItems;
        allItems.reserve(nearN);
        for (int i = 0; i < nearN; ++i)
        {
            if (!nearRows[i].worldDropOrChest) continue; // ONLY items dropped on map or in chests
            const uint32_t k = nearRows[i].itemKey;
            if (!k) continue;
            if (Checklist::IsOwned(k)) continue; // Collected items never appear in the nearby cards
            const Item* it = ItemDb::Find(k);
            if (!IsPopInGearItem(it)) continue; // ONLY Sets or Tier 3+ Weapons, Armor, Accessories, Shields
            bool dup = false;
            for (PopInItem& ex : allItems)
            {
                if (ex.key == k)
                {
                    if (nearRows[i].dist < ex.dist)
                    {
                        ex.dist = nearRows[i].dist;
                        ex.dx = nearRows[i].x - s.playerX;
                        ex.dz = nearRows[i].z - s.playerZ;
                    }
                    dup = true;
                    break;
                }
            }
            if (!dup)
                allItems.push_back({ k, nearRows[i].dist, nearRows[i].x - s.playerX, nearRows[i].z - s.playerZ, nearRows[i].checklistMissing });
        }

        // Remove a card immediately if it was collected while the pop-in was visible.
        if (s_popState.active)
        {
            s_popStableKeys.erase(std::remove_if(s_popStableKeys.begin(), s_popStableKeys.end(),
                [](uint32_t key) { return Checklist::IsOwned(key); }), s_popStableKeys.end());
            s_popState.items.erase(std::remove_if(s_popState.items.begin(), s_popState.items.end(),
                [](const PopInItem& item) { return Checklist::IsOwned(item.key); }), s_popState.items.end());
            if (s_popState.items.empty())
            {
                s_popState.active = false;
                s_popState.wasHovered = false;
                s_popShownAt = now;
            }
        }

        if (allItems.empty())
        {
            if (s_popState.active)
            {
                if (s_popState.wasHovered) s_popShownAt = now;
                if ((now - s_popShownAt) >= kPopDurationMs && !s_popState.wasHovered)
                {
                    for (uint32_t pk : s_popStableKeys) stampKey(pk);
                    s_popStableKeys.clear();
                    s_popState.active = false;
                    s_popState.items.clear();
                }
            }
            return;
        }

        std::stable_sort(allItems.begin(), allItems.end(), [](const PopInItem& a, const PopInItem& b) {
            return a.dist < b.dist;
        });

        // Keep active items still in range during their 20s window, plus newly eligible (non-cooldown) items
        std::vector<PopInItem> eligible;
        eligible.reserve(allItems.size());
        for (const PopInItem& cand : allItems)
        {
            const bool inActivePair = s_popState.active &&
                (std::find(s_popStableKeys.begin(), s_popStableKeys.end(), cand.key) != s_popStableKeys.end());
            if (inActivePair || !isCoolingDown(cand.key))
                eligible.push_back(cand);
        }

        if (eligible.empty())
        {
            if (s_popState.active)
            {
                if (s_popState.wasHovered) s_popShownAt = now;
                if ((now - s_popShownAt) >= kPopDurationMs && !s_popState.wasHovered)
                {
                    for (uint32_t pk : s_popStableKeys) stampKey(pk);
                    s_popStableKeys.clear();
                    s_popState.active = false;
                    s_popState.items.clear();
                }
            }
            return;
        }

        // Pick top 2 closest items with 2.0m hysteresis against camera jitter
        std::vector<PopInItem> items;
        items.reserve(2);
        const float cutDist = (eligible.size() >= 2 ? eligible[1].dist : eligible[0].dist) + 2.0f;
        for (uint32_t prevK : s_popStableKeys)
        {
            if (items.size() >= 2) break;
            for (const PopInItem& cand : eligible)
            {
                if (cand.key == prevK && cand.dist <= cutDist)
                {
                    items.push_back(cand);
                    break;
                }
            }
        }
        for (const PopInItem& cand : eligible)
        {
            if (items.size() >= 2) break;
            bool already = false;
            for (const PopInItem& cur : items)
                if (cur.key == cand.key) { already = true; break; }
            if (!already) items.push_back(cand);
        }

        // Check if a genuinely fresh (not-cooling-down) item entered the top 2
        bool hasFreshItem = false;
        for (const PopInItem& cur : items)
        {
            if (std::find(s_popStableKeys.begin(), s_popStableKeys.end(), cur.key) == s_popStableKeys.end())
            {
                hasFreshItem = true;
                break;
            }
        }

        if (!s_popState.active || hasFreshItem)
        {
            // Stamp any item that just cycled out so it cannot re-trigger within 3 minutes
            for (uint32_t prevK : s_popStableKeys)
            {
                bool kept = false;
                for (const PopInItem& cur : items) if (cur.key == prevK) { kept = true; break; }
                if (!kept) stampKey(prevK);
            }
            s_popStableKeys.clear();
            for (const PopInItem& cur : items)
            {
                s_popStableKeys.push_back(cur.key);
                stampKey(cur.key);
            }
            s_popShownAt = now;
            s_popState.active = true;
        }

        if (s_popState.wasHovered) s_popShownAt = now;
        const ULONGLONG elapsed = (now >= s_popShownAt) ? (now - s_popShownAt) : 0;
        if (elapsed >= kPopDurationMs)
        {
            for (uint32_t pk : s_popStableKeys) stampKey(pk);
            s_popStableKeys.clear();
            s_popState.active = false;
            s_popState.items.clear();
            return;
        }

        // Keep timestamps fresh while visible so the full 3-minute cooldown starts from disappearance
        for (uint32_t pk : s_popStableKeys) stampKey(pk);

        s_popState.items = std::move(items);
        s_popState.fadeAlpha = (elapsed > (kPopDurationMs - 850))
            ? std::clamp(static_cast<float>(kPopDurationMs - elapsed) / 850.0f, 0.0f, 1.0f)
            : 1.0f;
        s_popState.timeFrac = 1.0f - std::clamp(static_cast<float>(elapsed) / static_cast<float>(kPopDurationMs), 0.0f, 1.0f);
    }

    static const char* ItemDisplayName(const Item* it);

    struct LootTickerItem
    {
        uint32_t    itemKey = 0;
        std::string name;
        int         tier = 1;
        int64_t     count = 0;
        DWORD       expiresAt = 0;
        bool        hasGoal = false;
        int         goalHave = 0;
        int         goalNeed = 0;
    };
    static std::vector<LootTickerItem> s_lootTicker;
    static constexpr DWORD  kLootTickerDurationMs = 3000;
    static constexpr size_t kLootTickerMaxVisible = 5;

    static void RefreshLootTicker()
    {
        const State& st = State::Get();
        if (!st.dataReady.load(std::memory_order_acquire))
            return;

        const DWORD now = GetTickCount();
        ml::loot::hooks::LootLogEntry drained[16];
        const int n = ml::loot::hooks::DrainLootTicker(drained, 16);
        for (int i = 0; i < n; ++i)
        {
            const Item* it = ItemDb::ByRow(drained[i].row);
            if (!it || it->name.empty()) continue;
            CraftRoute::NoteLoot(it->key, drained[i].count); // Auto-GPS advances on pickups

            int have = 0, need = 0;
            const bool hasGoal = Checklist::MatchesActiveGoalNeed(*it, &have, &need);

            const char* dispName = ItemDisplayName(it);
            const std::string resolvedName = (dispName && *dispName) ? dispName : it->name;

            bool merged = false;
            for (auto& cur : s_lootTicker)
            {
                if (cur.itemKey == it->key)
                {
                    cur.name = resolvedName;
                    cur.count += drained[i].count;
                    cur.expiresAt = now + kLootTickerDurationMs;
                    cur.hasGoal = hasGoal;
                    cur.goalHave = have;
                    cur.goalNeed = need;
                    merged = true;
                    break;
                }
            }
            if (!merged)
            {
                if (s_lootTicker.size() >= kLootTickerMaxVisible)
                    s_lootTicker.erase(s_lootTicker.begin());
                LootTickerItem item;
                item.itemKey   = it->key;
                item.name      = resolvedName;
                item.tier      = it->tier;
                item.count     = drained[i].count;
                item.expiresAt = now + kLootTickerDurationMs;
                item.hasGoal   = hasGoal;
                item.goalHave  = have;
                item.goalNeed  = need;
                s_lootTicker.push_back(std::move(item));
            }
        }

        s_lootTicker.erase(
            std::remove_if(s_lootTicker.begin(), s_lootTicker.end(), [now](const LootTickerItem& item) {
                return static_cast<LONG>(item.expiresAt - now) <= 0;
            }),
            s_lootTicker.end());

        if (CraftRoute::Active())
        {
            const loot::Status ls = loot::GetStatus();
            CraftRoute::Tick(ls.hasPos, ls.playerX, ls.playerY, ls.playerZ);
        }
    }

    enum class NavTargetKind : uint8_t
    {
        None = 0,
        CraftRoute,
        ChainRoute,
        FollowedPin,
        TrackedItem,
    };

    struct ActiveNavigationTarget
    {
        bool          active = false;
        NavTargetKind kind = NavTargetKind::None;
        uint32_t      pinId = 0;
        uint32_t      itemKey = 0;
        bool          hasCoords = false;
        float         x = 0.0f, y = 0.0f, z = 0.0f;
        bool          isStation = false;
        size_t        routeIndex = 0;
        size_t        routeTotal = 0;
        std::string   label;
    };

    static const char* ItemDisplayName(const Item* it);

    static ActiveNavigationTarget GetActiveNavigationTarget(const RadarOptions& opt,
                                                              const loot::Status* ls = nullptr,
                                                              bool autoClearOwnedPin = true);

    bool WantsDraw()
    {
        const State& st = State::Get();
        const bool dataReady = st.dataReady.load(std::memory_order_acquire);
        if (dataReady)
        {
            RefreshPopInState();
            RefreshLootTicker();
        }
        if (st.menuOpen) return true;
        if (dataReady)
        {
            // Keep the HUD render path alive while a destination, radar, compass, or Auto-GPS is active
            // during an active playable gameplay session (never on main menu / character select / loading).
            const RadarOptions ro = MapPins::GetOptions();
            const ActiveNavigationTarget nav = GetActiveNavigationTarget(ro, nullptr, false);
            if ((nav.active || ro.radarHud || ro.topCompass || ro.trackerHud) &&
                IsGameplayHudActive())
                return true;
            if (s_popState.active && !s_popState.items.empty()) return true;
            if (!s_lootTicker.empty()) return true;
        }
        const ml::game::WorldMapSnapshot gameMap = ml::game::ReadWorldMapSnapshot();
        if (gameMap.known && gameMap.open) return true;
        if (ml::game::ReadStorageSnapshot().personalOpen) return true;
        return (Settings::Get().showHud || st.noticeImportant) && st.notice[0] && static_cast<LONG>(st.noticeUntil - GetTickCount()) > 0;
    }

    // --- helpers ------------------------------------------------------------
    static std::string Lower(const std::string& s)
    {
        std::string r;
        r.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i)
        {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c == 0xC3 && i + 1 < s.size())
            {
                const unsigned char n = static_cast<unsigned char>(s[i + 1]);
                char mapped = 0;
                if ((n >= 0x80 && n <= 0x85) || (n >= 0xA0 && n <= 0xA5)) mapped = 'a';
                else if (n == 0x87 || n == 0xA7) mapped = 'c';
                else if ((n >= 0x88 && n <= 0x8B) || (n >= 0xA8 && n <= 0xAB)) mapped = 'e';
                else if ((n >= 0x8C && n <= 0x8F) || (n >= 0xAC && n <= 0xAF)) mapped = 'i';
                else if (n == 0x91 || n == 0xB1) mapped = 'n';
                else if ((n >= 0x92 && n <= 0x96) || (n >= 0xB2 && n <= 0xB6)) mapped = 'o';
                else if ((n >= 0x99 && n <= 0x9C) || (n >= 0xB9 && n <= 0xBC)) mapped = 'u';
                else if (n == 0x9D || n == 0xBD || n == 0xBF) mapped = 'y';
                if (mapped) { r.push_back(mapped); ++i; continue; }
            }
            r.push_back(static_cast<char>(std::tolower(c)));
        }
        return r;
    }
    static unsigned char FoldUtf8Char(std::string_view s, size_t& i)
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size())
        {
            const unsigned char n = static_cast<unsigned char>(s[i + 1]);
            unsigned char mapped = 0;
            if ((n >= 0x80 && n <= 0x85) || (n >= 0xA0 && n <= 0xA5)) mapped = 'a';
            else if (n == 0x87 || n == 0xA7) mapped = 'c';
            else if ((n >= 0x88 && n <= 0x8B) || (n >= 0xA8 && n <= 0xAB)) mapped = 'e';
            else if ((n >= 0x8C && n <= 0x8F) || (n >= 0xAC && n <= 0xAF)) mapped = 'i';
            else if (n == 0x91 || n == 0xB1) mapped = 'n';
            else if ((n >= 0x92 && n <= 0x96) || (n >= 0xB2 && n <= 0xB6)) mapped = 'o';
            else if ((n >= 0x99 && n <= 0x9C) || (n >= 0xB9 && n <= 0xBC)) mapped = 'u';
            else if (n == 0x9D || n == 0xBD || n == 0xBF) mapped = 'y';
            if (mapped) { ++i; return mapped; }
        }
        return static_cast<unsigned char>(std::tolower(c));
    }
    static bool Contains(std::string_view hay, std::string_view needleLower)
    {
        if (needleLower.empty()) return true;
        if (hay.empty()) return false;
        const size_t hLen = hay.size();
        const size_t nLen = needleLower.size();
        for (size_t i = 0; i < hLen; ++i)
        {
            size_t hi = i;
            size_t ni = 0;
            bool matched = true;
            while (ni < nLen)
            {
                if (hi >= hLen) { matched = false; break; }
                const unsigned char hc = FoldUtf8Char(hay, hi);
                const unsigned char nc = static_cast<unsigned char>(needleLower[ni]);
                if (hc != nc) { matched = false; break; }
                ++hi;
                ++ni;
            }
            if (matched) return true;
        }
        return false;
    }
    // Where the last item ends, in the coordinates SameLine takes.
    static float ItemRight()
    {
        return ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetScrollX();
    }

    // A column as wide as the widest text drawn in it. The layout was drawn
    // around the English with fixed offsets, and a translation is often a
    // third longer and ran under the next column. The width is measured as
    // the rows are drawn and applied from the next frame on, so a group of
    // rows lines up, and the English offset stays the minimum so nothing
    // moves for a language that fits.
    struct FitColumn
    {
        float minPx;
        float widest = 0, pending = 0;
        int   frame = -1;
        // Call after drawing this column's text: it is measured, then the
        // cursor is placed at the start of the next column.
        void Next()
        {
            const int f = ImGui::GetFrameCount();
            if (f != frame) { widest = pending; pending = 0; frame = f; }
            const float r = ItemRight();
            if (r > pending) pending = r;
            const float a = minPx * g_scale, b = widest + 16 * g_scale;
            ImGui::SameLine(a > b ? a : b);
        }
    };
    static FitColumn s_rowLabel{ 260 }, s_rowValue{ 400 };   // key and pad rows
    static FitColumn s_statusLabel{ 220 };                   // the Status tab's rows
    static FitColumn s_linkLabel{ 110 };

    static void Help(const char* text)
    {
        ImGuiWindow* win = ImGui::GetCurrentWindow();
        const float rightEdge = std::min(ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x,
                                         win->WorkRect.Max.x);
        const float needW = ImGui::CalcTextSize("(?)").x + ImGui::GetStyle().ItemSpacing.x + 10.0f * g_scale;
        if (ImGui::GetItemRectMax().x + needW <= rightEdge)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(?)");
        }
        if (ImGui::BeginItemTooltip())
        {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
            ImGui::TextUnformatted(TR(text));
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
    static bool CfgToggle(const char* label, bool* value, const char* help = nullptr)
    {
        const float availW = ImGui::GetContentRegionAvail().x;
        const float helpReserve = 36.0f * g_scale;
        const float toggleW = std::min(std::max(140.0f * g_scale, availW - helpReserve), 520.0f * g_scale - helpReserve);
        const bool changed = ml::ui::Widgets::Toggle(label, value, nullptr, g_scale, toggleW);
        if (help && help[0]) Help(help);
        return changed;
    }
    static bool TriState(const char* id, int& value)
    {
        bool changed = false;
        ImGui::PushID(id);
        if (ImGui::RadioButton(TR("default"), value == 0)) { value = 0; changed = true; }
        ImGui::SameLine();
        if (ImGui::RadioButton(TR("always"), value == 1)) { value = 1; changed = true; }
        ImGui::SameLine();
        if (ImGui::RadioButton(TR("never"), value == -1)) { value = -1; changed = true; }
        ImGui::PopID();
        return changed;
    }
    static void OnOff(const char* label, bool on, const char* onText = "yes", const char* offText = "no")
    {
        ImGui::TextUnformatted(TR(label));
        s_statusLabel.Next();
        ImGui::TextColored(on ? kGood : kWarn, "%s", on ? TR(onText) : TR(offText));
    }

    struct BindingRowLayout
    {
        float rowX     = 0.0f;
        float rowY     = 0.0f;
        float rowW     = 0.0f;
        float labelW   = 0.0f;
        float pillX    = 0.0f;
        float pillW    = 0.0f;
        float col3X    = 0.0f;
        float col3W    = 0.0f;
        float primaryW = 0.0f;
        float clearW   = 0.0f;
        float btnGap   = 0.0f;
        float btnH     = 0.0f;
        float padX     = 10.0f;
        float padY     = 4.0f;
    };

    static BindingRowLayout CalcBindingRowLayout(const char* primaryLabel)
    {
        BindingRowLayout L;
        const ImVec2 cur = ImGui::GetCursorScreenPos();
        L.rowX   = cur.x;
        L.rowY   = cur.y;
        L.rowW   = std::max(320.0f * g_scale, ImGui::GetContentRegionAvail().x);
        L.padX   = 10.0f;
        L.padY   = 4.0f;
        L.btnH   = ImGui::GetFontSize() + L.padY * 2.0f * g_scale;
        L.btnGap = 6.0f * g_scale;

        const float pTextW = std::max(ImGui::CalcTextSize(primaryLabel).x,
                                      std::max(ImGui::CalcTextSize(TR("Set")).x, ImGui::CalcTextSize(TR("Rebind")).x));
        const float cTextW = ImGui::CalcTextSize(TR("Clear")).x;
        L.primaryW = std::ceil(std::max(74.0f * g_scale, pTextW + L.padX * 2.0f * g_scale));
        L.clearW   = std::ceil(std::max(60.0f * g_scale, cTextW + L.padX * 2.0f * g_scale));
        L.col3W    = L.primaryW + L.btnGap + L.clearW;

        const float notSetW = ImGui::CalcTextSize(TR("not set")).x + 24.0f * g_scale;
        L.pillW = std::ceil(std::min(184.0f * g_scale, std::max(std::max(132.0f * g_scale, notSetW), L.rowW * 0.22f)));

        const float colGap = 12.0f * g_scale;
        L.labelW = std::max(120.0f * g_scale, L.rowW - L.pillW - L.col3W - colGap * 2.0f);
        L.pillX  = L.rowX + L.labelW + colGap;
        L.col3X  = L.pillX + L.pillW + colGap;
        return L;
    }

    static void DrawBindingPill(ImDrawList* dl, float x, float y, float w, float h, const char* text, bool isBound)
    {
        const ImVec2 p0(x, y);
        const ImVec2 p1(x + w, y + h);
        const float r = 3.0f * g_scale;
        dl->AddRectFilled(p0, p1, IM_COL32(10, 12, 16, 224), r);
        const ImU32 rimCol = isBound ? IM_COL32(196, 173, 132, 118) : IM_COL32(137, 145, 160, 56);
        dl->AddRect(p0, p1, rimCol, r, 0, 1.0f * g_scale);

        ImFont* font = ImGui::GetFont();
        const float fontSz = ImGui::GetFontSize();
        char fitBuf[96];
        const float maxTextW = std::max(24.0f * g_scale, w - 14.0f * g_scale);
        const char* shown = FitCardLabelBuf(font, fontSz, text ? text : "", maxTextW, fitBuf, sizeof fitBuf);
        const ImVec2 tsz = font->CalcTextSizeA(fontSz, FLT_MAX, 0.0f, shown);
        const ImVec2 tp(x + (w - tsz.x) * 0.5f, y + (h - tsz.y) * 0.5f);
        const ImU32 txtCol = isBound
            ? ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kGoldChamp)
            : IM_COL32(142, 149, 162, 178);
        dl->AddText(font, fontSz, tp, txtCol, shown);
    }

    static void FinishBindingRow(ImDrawList* dl, const BindingRowLayout& L, float rowBottomY, bool drawDivider)
    {
        if (drawDivider)
        {
            const float divY = rowBottomY + 5.0f * g_scale;
            dl->AddLine(ImVec2(L.rowX, divY), ImVec2(L.rowX + L.rowW, divY), IM_COL32(196, 173, 132, 34), 1.0f * g_scale);
            ImGui::SetCursorScreenPos(ImVec2(L.rowX, divY + 6.0f * g_scale));
        }
        else
        {
            ImGui::SetCursorScreenPos(ImVec2(L.rowX, rowBottomY + 2.0f * g_scale));
        }
        ImGui::Dummy(ImVec2(L.rowW, 0.0f));
    }

    // One row of the key table: name, current key, rebind button, capture state.
    // Capturing a pad shortcut: hold two buttons, let go, and whatever was
    // held at the widest point is the shortcut. Waiting for the release is what
    // lets someone press them slightly apart, which everyone does.
    static bool PadRow(const char* label, unsigned& mask, int target, bool drawDivider = true)
    {
        State& st = State::Get();
        bool dirty = false;
        ImGui::PushID(target);

        const BindingRowLayout L = CalcBindingRowLayout(TR("Set"));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const char* lbl = TR(label);
        const float lblH = ImGui::CalcTextSize(lbl, nullptr, false, L.labelW).y;
        const float rowContentH = std::max(L.btnH, lblH);

        // Column 1: Action label
        ImGui::SetCursorScreenPos(ImVec2(L.rowX, L.rowY + (rowContentH - lblH) * 0.5f));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + L.labelW);
        ImGui::TextColored(ml::ui::Tokens::kIvoryText, "%s", lbl);
        ImGui::PopTextWrapPos();
        float rowBottomY = std::max(L.rowY + rowContentH, ImGui::GetItemRectMax().y);

        // Column 2: Recessed binding pill
        const char* rawPad = hooks::PadChordName(mask);
        const bool isBound = (mask != 0 && rawPad && std::strcmp(rawPad, "not set") != 0);
        const char* padDisp = isBound ? rawPad : TR("not set");
        const float btnY = L.rowY + (rowContentH - L.btnH) * 0.5f;
        DrawBindingPill(dl, L.pillX, btnY, L.pillW, L.btnH, padDisp, isBound);

        // Column 3: Uniform action buttons / capture state
        const ImVec4 rowBorder = ml::ui::Tokens::kHairline;
        const ImVec4 clearBorder(kCrimsonHi.x, kCrimsonHi.y, kCrimsonHi.z, 0.44f);
        const ImVec4 clearHover(kCrimson.x, kCrimson.y, kCrimson.z, 0.26f);

        ImGui::SetCursorScreenPos(ImVec2(L.col3X, btnY));
        if (st.rebindCapture && g_rebindTarget == target)
        {
            static unsigned s_widest = 0;
            const unsigned held = hooks::PadButtons();
            if (held) s_widest |= held;
            int bits = 0;
            for (unsigned v = s_widest; v; v &= v - 1) ++bits;
            if (KeyDown(VK_ESCAPE)) { s_widest = 0; st.rebindCapture = false; g_rebindTarget = -1; }
            else if (!held && bits >= 2) { mask = s_widest; s_widest = 0; dirty = true; st.rebindCapture = false; g_rebindTarget = -1; }
            else if (!held && bits == 1) { s_widest = 0; }   // one button is not a shortcut, start over
            else
            {
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + L.col3W);
                if (bits) ImGui::TextColored(Accent(), TR("%s, let go to keep it"), hooks::PadChordName(s_widest));
                else ImGui::TextColored(Accent(), "%s", TR("hold two buttons (Escape cancels)"));
                ImGui::PopTextWrapPos();
                rowBottomY = std::max(rowBottomY, ImGui::GetItemRectMax().y);
            }
        }
        else if (!st.rebindCapture)
        {
            if (PrettyButton(TR("Set"), false, nullptr, L.padX, L.padY, 3.0f, &rowBorder, nullptr, L.primaryW))
            {
                st.rebindCapture = true;
                g_rebindTarget = target;
            }
            if (mask)
            {
                ImGui::SameLine(0.0f, L.btnGap);
                if (PrettyButton(TR("Clear"), false, nullptr, L.padX, L.padY, 3.0f, &clearBorder, &clearHover, L.clearW))
                {
                    mask = 0;
                    dirty = true;
                }
            }
            rowBottomY = std::max(rowBottomY, ImGui::GetItemRectMax().y);
        }

        FinishBindingRow(dl, L, rowBottomY, drawDivider);
        ImGui::PopID();
        return dirty;
    }

    // Rebind's state while it listens, reset each time Rebind is clicked so a
    // capture the menu closed on cannot hand a stale modifier to the next.
    struct Capture
    {
        int  mod = 0;        // a modifier held down on its own, bound when let go
        bool wait = false;   // a combination was refused: bind nothing until every key is up
        bool combo = false;  // a combination was tried: say why it was refused
    };
    static Capture s_cap;

    // One frame of listening. Returns the key to bind, 0 for Escape, or -1 to
    // keep listening. Every key here is bound bare, and State::HotkeysFree
    // keeps a key quiet while Ctrl or Alt is held, so a combination can never
    // fire. A modifier on its own can be bound (trowieuk1 put the menu on
    // Ctrl), which made the old loop bind Left Ctrl the instant anyone started
    // a Ctrl+key combination: Ctrl goes down a frame before the key. Ahplla
    // tried combinations on 25 September 2026 and none of them read. So a
    // modifier is bound only when it is let go with nothing pressed alongside
    // it, and a key pressed with Ctrl or Alt held, or a second modifier, is
    // refused. The refusal holds until every key is up, because the keys of a
    // combination come up in any order and letting Ctrl go first would
    // otherwise bind the key that was just refused.
    static int CaptureStep(Capture& c, bool (*down)(int))
    {
        if (down(VK_ESCAPE)) return 0;
        const bool ctrlAlt = down(VK_LCONTROL) || down(VK_RCONTROL) || down(VK_LMENU) || down(VK_RMENU);
        int key = 0, mods = 0, otherMod = 0;
        for (int k = 0x08; k < 0xFF; ++k)
        {
            if (k == VK_LBUTTON || k == VK_RBUTTON || k == VK_SHIFT || k == VK_CONTROL || k == VK_MENU) continue;
            if (!down(k)) continue;
            const bool mod = k == VK_LSHIFT || k == VK_RSHIFT || k == VK_LCONTROL || k == VK_RCONTROL || k == VK_LMENU || k == VK_RMENU;
            if (!mod) { if (!key) key = k; continue; }
            ++mods;
            if (k != c.mod) otherMod = k;
        }
        if (c.wait)
        {
            if (!key && !mods) c.wait = false;
            return -1;
        }
        if (key)
        {
            if (!ctrlAlt) return key;
            c.combo = true; c.wait = true; c.mod = 0;
            return -1;
        }
        if (mods)
        {
            if (!c.mod && mods == 1) c.mod = otherMod;
            else if (otherMod) { c.combo = true; c.wait = true; c.mod = 0; }
            return -1;
        }
        const int m = c.mod;
        c.mod = 0;
        return m ? m : -1;
    }

    // One key does one job on the Keys tab. micha31303 set the menu key to
    // Home, which watch mode already had, and the two handlers then undid each
    // other on every press: the menu came up in watch mode and never closed.
    // A key taken from another row leaves that row unbound, and the menu key
    // is never taken, because the menu is where keys get bound again. Each
    // row writes its label down as it draws; the labels stay literal at the
    // KeyRow calls because that is where the translation template finds them.
    static const char* s_keyRowLabel[6] = {};
    static const char* KeyRowLabel(int target)
    {
        return target >= 0 && target < 6 && s_keyRowLabel[target] ? s_keyRowLabel[target] : "another key";
    }
    static int* KeySlot(Config& c, int target)
    {
        switch (target)
        {
        case 0: return &c.menuKey;
        case 1: return &c.keyToggle;
        case 2: return &c.keyBurst;
        case 3: return &c.keyWatch;
        case 4: return &c.keyOwned;
        case 5: return &c.keyMarkChest;
        }
        return nullptr;
    }

    // False when the key is the menu's and this row is another one.
    static bool TakeKey(Config& c, int target, int vk)
    {
        char msg[200];
        for (int t = 0; t < 6; ++t)
        {
            int* other = KeySlot(c, t);
            if (t == target || !other || *other != vk) continue;
            if (t == 0)
            {
                snprintf(msg, sizeof msg, TR("CrimsonQoL: %s opens this menu, so it cannot do that as well."), Settings::KeyName(vk));
                LOG("[menu] %s refused for %s: it is the menu key", Settings::KeyName(vk), KeyRowLabel(target));
                State::Get().Notify(msg, 5000);
                return false;
            }
            *other = 0;
            snprintf(msg, sizeof msg, TR("CrimsonQoL: %s moved here from \"%s\", which has no key now."),
                     Settings::KeyName(vk), TR(KeyRowLabel(t)));
            LOG("[menu] %s moved from %s to %s", Settings::KeyName(vk), KeyRowLabel(t), KeyRowLabel(target));
            State::Get().Notify(msg, 5000);
        }
        return true;
    }

    static bool KeyRow(const char* label, Config& c, int target, const char* helpText = nullptr, bool drawDivider = true)
    {
        State& st = State::Get();
        bool dirty = false;
        s_keyRowLabel[target] = label;
        int& vk = *KeySlot(c, target);
        ImGui::PushID(target);

        const BindingRowLayout L = CalcBindingRowLayout(TR("Rebind"));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const char* lbl = TR(label);
        const bool hasHelp = (helpText && helpText[0]);
        const float helpReserve = hasHelp ? (ImGui::CalcTextSize("(?)").x + 10.0f * g_scale) : 0.0f;
        const float textWrapW = std::max(80.0f * g_scale, L.labelW - helpReserve);
        const float lblH = ImGui::CalcTextSize(lbl, nullptr, false, textWrapW).y;
        const float rowContentH = std::max(L.btnH, lblH);

        // Column 1: Action label (+ optional inline help marker)
        ImGui::SetCursorScreenPos(ImVec2(L.rowX, L.rowY + (rowContentH - lblH) * 0.5f));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + textWrapW);
        ImGui::TextColored(ml::ui::Tokens::kIvoryText, "%s", lbl);
        ImGui::PopTextWrapPos();
        float rowBottomY = std::max(L.rowY + rowContentH, ImGui::GetItemRectMax().y);
        if (hasHelp)
        {
            ImGui::SameLine(0.0f, 6.0f * g_scale);
            ImGui::TextDisabled("(?)");
            if (ImGui::BeginItemTooltip())
            {
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
                ImGui::TextUnformatted(TR(helpText));
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }

        // Column 2: Recessed binding pill
        const char* rawKey = Settings::KeyName(vk);
        const bool isBound = (vk != 0 && rawKey && std::strcmp(rawKey, "not set") != 0);
        const char* keyDisp = isBound ? rawKey : TR("not set");
        const float btnY = L.rowY + (rowContentH - L.btnH) * 0.5f;
        DrawBindingPill(dl, L.pillX, btnY, L.pillW, L.btnH, keyDisp, isBound);

        // Column 3: Uniform action buttons / capture state
        const ImVec4 rowBorder = ml::ui::Tokens::kHairline;
        const ImVec4 clearBorder(kCrimsonHi.x, kCrimsonHi.y, kCrimsonHi.z, 0.44f);
        const ImVec4 clearHover(kCrimson.x, kCrimson.y, kCrimson.z, 0.26f);

        ImGui::SetCursorScreenPos(ImVec2(L.col3X, btnY));
        if (st.rebindCapture && g_rebindTarget == target)
        {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + L.col3W);
            ImGui::TextColored(Accent(), "%s", TR("press a key (Escape cancels)"));
            ImGui::PopTextWrapPos();
            rowBottomY = std::max(rowBottomY, ImGui::GetItemRectMax().y);
            if (s_cap.combo)
            {
                ImGui::SetCursorScreenPos(ImVec2(L.rowX, rowBottomY + 3.0f * g_scale));
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + L.rowW);
                ImGui::TextColored(kWarn, "%s", TR("One key on its own. Ctrl and Alt combinations are never read, because these keys stay quiet while Ctrl or Alt is held."));
                ImGui::PopTextWrapPos();
                rowBottomY = std::max(rowBottomY, ImGui::GetItemRectMax().y);
            }
            const int got = CaptureStep(s_cap, KeyDown);
            if (got > 0 && got != vk && TakeKey(c, target, got)) { vk = got; dirty = true; }
            if (got >= 0) { st.rebindCapture = false; g_rebindTarget = -1; s_cap = Capture{}; }
        }
        else if (!st.rebindCapture)
        {
            if (PrettyButton(TR("Rebind"), false, nullptr, L.padX, L.padY, 3.0f, &rowBorder, nullptr, L.primaryW))
            {
                st.rebindCapture = true; g_rebindTarget = target;
                s_cap = Capture{};
            }
            // Every key but the menu's own can be left unbound, which is what
            // the pad rows below have always allowed. Ahplla asked for it on 25
            // September 2026: a controller player with every spare key taken by
            // other mods, and a 0 in the ini came back as the default. The
            // menu key stays, because the menu is where a key gets bound again.
            if (target != 0 && vk)
            {
                ImGui::SameLine(0.0f, L.btnGap);
                if (PrettyButton(TR("Clear"), false, nullptr, L.padX, L.padY, 3.0f, &clearBorder, &clearHover, L.clearW))
                {
                    vk = 0;
                    dirty = true;
                }
            }
            rowBottomY = std::max(rowBottomY, ImGui::GetItemRectMax().y);
        }

        FinishBindingRow(dl, L, rowBottomY, drawDivider);
        ImGui::PopID();
        return dirty;
    }

    // --- tabs ---------------------------------------------------------------
    // Two-click confirm for anything that overwrites or discards. The first
    // click arms the button, a second within four seconds does it, and only one
    // button is ever armed. Touching anything else disarms it.
    static std::string s_armed;
    static DWORD       s_armedUntil = 0;

    static bool Armed(const char* id)
    {
        return s_armed == id && static_cast<LONG>(s_armedUntil - GetTickCount()) > 0;
    }

    static bool ConfirmButtonBody(const char* id, const char* label, const char* armedLabel, bool needsConfirm);

    // Presets and Backups each have a button labelled Delete on the same
    // page. ImGui makes a widget's id from its label, so the two shared one
    // id and the menu drew its "2 visible items with conflicting ID" box
    // over the page. Pushing the caller's own id keeps every button apart
    // whatever its label says.
    static bool ConfirmButton(const char* id, const char* label, const char* armedLabel, bool needsConfirm)
    {
        ImGui::PushID(id);
        const bool go = ConfirmButtonBody(id, label, armedLabel, needsConfirm);
        ImGui::PopID();
        return go;
    }

    static bool ConfirmButtonBody(const char* id, const char* label, const char* armedLabel, bool needsConfirm)
    {
        if (!needsConfirm)
        {
            if (!ImGui::Button(label)) return false;
            s_armed.clear();
            return true;
        }
        if (Armed(id))
        {
            ImGui::PushStyleColor(ImGuiCol_Button, kCrimson);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kCrimsonHi);
            const bool go = ImGui::Button(armedLabel);
            ImGui::PopStyleColor(2);
            if (go) { s_armed.clear(); return true; }
            return false;
        }
        if (ImGui::Button(label)) { s_armed = id; s_armedUntil = GetTickCount() + 4000; }
        return false;
    }

    static bool PrettyConfirmButton(const char* id, const char* label, const char* armedLabel,
                                    bool needsConfirm, float padX = 12.0f, float padY = 5.0f,
                                    float rounding = 3.0f, bool destructive = false)
    {
        ImGui::PushID(id);
        bool go = false;
        const ImVec4 neutralBorder = ml::ui::Tokens::kHairline;
        const ImVec4 dangerBorder(kCrimsonHi.x, kCrimsonHi.y, kCrimsonHi.z, 0.48f);
        const ImVec4 dangerHover(kCrimson.x, kCrimson.y, kCrimson.z, 0.28f);
        const ImVec4 dangerText(0.92f, 0.68f, 0.66f, 0.96f);

        auto drawUnarmed = [&]() -> bool {
            if (destructive)
                ImGui::PushStyleColor(ImGuiCol_Text, dangerText);
            const bool pressed = PrettyButton(label, false, nullptr, padX, padY, rounding,
                                              destructive ? &dangerBorder : &neutralBorder,
                                              destructive ? &dangerHover : nullptr);
            if (destructive)
                ImGui::PopStyleColor();
            return pressed;
        };

        if (!needsConfirm)
        {
            if (drawUnarmed()) { s_armed.clear(); go = true; }
        }
        else if (Armed(id))
        {
            if (PrettyButton(armedLabel, true, nullptr, padX, padY, rounding))
            {
                s_armed.clear();
                go = true;
            }
        }
        else if (drawUnarmed())
        {
            s_armed = id;
            s_armedUntil = GetTickCount() + 4000;
        }
        ImGui::PopID();
        return go;
    }

    static bool SaveCollectionNow();
    static void ReloadCollectionState(bool stampEmptyChecklist = false);
    static void DrawOperatingModeSection(Config& c);
    static void DrawProfilesSection(Config& c);

    // Presets capture settings; backups also include the saved collection state.
    static void DrawPresets()
    {
        Section(TR("Presets"));
        static std::string s_names[64];
        static int   s_count = -1;
        static int   s_sel = -1;
        static char  s_name[48] = "";
        static std::string s_baks[64];
        static int   s_bakRules[64] = {};
        static bool  s_bakCollection[64] = {};
        static int   s_bakCount = -1;
        static int   s_bakSel = 0;
        static char  s_said[128] = "";
        static DWORD s_saidUntil = 0;
        auto refresh = [&] {
            s_count = Settings::ListPresets(s_names, 64);
            if (s_sel >= s_count) s_sel = s_count - 1;
            s_bakCount = Settings::ListBackups(s_baks, 64);
            for (int i = 0; i < s_bakCount; ++i)
            {
                s_bakRules[i] = Settings::BackupRuleCount(s_baks[i].c_str());
                s_bakCollection[i] = Settings::BackupHasCollection(s_baks[i].c_str());
            }
            if (s_bakSel >= s_bakCount) s_bakSel = s_bakCount - 1;
            if (s_bakSel < 0 && s_bakCount > 0) s_bakSel = 0;
        };
        auto say = [&](const char* what) { snprintf(s_said, sizeof s_said, "%s", TR(what)); s_saidUntil = GetTickCount() + 5000; };
        if (s_count < 0) refresh();

        ImGui::SetNextItemWidth(240 * g_scale);
        const char* label = (s_sel >= 0 && s_sel < s_count) ? s_names[s_sel].c_str() : (s_count ? TR("pick one") : TR("none saved yet"));
        if (ImGui::BeginCombo("##preset", label))
        {
            for (int i = 0; i < s_count; ++i)
                if (ImGui::Selectable(s_names[i].c_str(), i == s_sel)) { s_sel = i; s_armed.clear(); }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        const bool have = s_sel >= 0 && s_sel < s_count;
        ImGui::BeginDisabled(!have);
        // Loading is cheap and undoable by loading another, so it just happens.
        // Saving over one cannot be undone, so that is the click that asks.
        if (ImGui::Button(TR("Load")))
        {
            s_armed.clear();
            if (Settings::LoadPreset(s_names[s_sel].c_str())) say("Preset loaded.");
            else say("That preset could not be read.");
        }
        if (ImGui::BeginItemTooltip()) { ImGui::TextUnformatted(TR("Replaces every setting and every class, tag and item rule with what the preset holds, and writes it to MasterLooter.ini. Nothing of the current settings is kept, so back them up first if you want them.")); ImGui::EndTooltip(); }
        ImGui::SameLine();
        if (ConfirmButton("preset.over", "Save over", "Overwrite it?", true))
        {
            if (Settings::SavePreset(s_names[s_sel].c_str())) say("Preset updated with the current settings.");
            else say("That preset could not be written.");
        }
        if (ImGui::BeginItemTooltip()) { ImGui::Text(TR("Writes the settings as they are now into \"%s\". Load it, change what you like, then save it back."), have ? s_names[s_sel].c_str() : ""); ImGui::EndTooltip(); }
        ImGui::SameLine();
        if (ConfirmButton("preset.delete", "Delete", "Delete for good?", true))
        {
            if (Settings::DeletePreset(s_names[s_sel].c_str())) { say("Preset deleted."); refresh(); }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(TR("Refresh"))) { refresh(); s_armed.clear(); }

        ImGui::SetNextItemWidth(240 * g_scale);
        if (ImGui::InputTextWithHint("##presetname", TR("name a new preset"), s_name, sizeof s_name)) s_armed.clear();
        ImGui::SameLine();
        const std::string clean = Settings::CleanPresetName(s_name);
        const bool exists = !clean.empty() && Settings::PresetExists(s_name);
        ImGui::BeginDisabled(clean.empty());
        if (ConfirmButton("preset.save", exists ? "Overwrite preset" : "Save as new preset", "Overwrite it?", exists))
        {
            if (Settings::SavePreset(s_name)) { say(exists ? "Preset overwritten." : "Preset saved."); s_name[0] = 0; refresh(); }
            else say("That name cannot be used.");
        }
        ImGui::EndDisabled();
        if (!clean.empty() && clean != s_name)
            ImGui::TextDisabled(TR("Saved as \"%s\": a preset name keeps letters, digits, spaces, dashes and underscores."), clean.c_str());
        else if (exists)
            ImGui::TextDisabled(TR("\"%s\" already exists. Saving over it asks first."), clean.c_str());

        Section(TR("Backups"));
        if (s_bakCount < 0) refresh();
        ImGui::SetNextItemWidth(240 * g_scale);
        // The date and how many rules it holds. A backup written after a reset
        // holds none, and the date alone gave no way to tell it from a real
        // one: Ahplla restored the newest few after DMM cleared his ini, got
        // defaults every time, and concluded restoring was broken.
        auto bakText = [&](int i) {
            const std::string when = Settings::BackupLabel(s_baks[i].c_str());
            char b[192];
            const char* contents = s_bakCollection[i] ? TR("settings and collection") : TR("settings only");
            if (s_bakRules[i] < 0) snprintf(b, sizeof b, "%s, %s", when.c_str(), contents);
            else snprintf(b, sizeof b, TR("%s, %d rules, %s"), when.c_str(), s_bakRules[i], contents);
            return std::string(b);
        };
        ImGui::SetNextItemWidth(300 * g_scale);
        const std::string bakLabel = (s_bakSel >= 0 && s_bakSel < s_bakCount)
                                   ? bakText(s_bakSel)
                                   : std::string(s_bakCount ? "pick one" : "none yet");
        if (ImGui::BeginCombo("##backup", bakLabel.c_str()))
        {
            for (int i = 0; i < s_bakCount; ++i)
            {
                const std::string one = bakText(i);
                if (ImGui::Selectable(one.c_str(), i == s_bakSel)) { s_bakSel = i; s_armed.clear(); }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        const bool haveBak = s_bakSel >= 0 && s_bakSel < s_bakCount;
        ImGui::BeginDisabled(!haveBak);
        if (ConfirmButton("backup.restore", "Restore", "Discard current settings and collection?", true))
        {
            if (Settings::RestoreBackup(s_baks[s_bakSel].c_str()))
            {
                if (s_bakCollection[s_bakSel])
                {
                    ReloadCollectionState(true);
                    loot::ResetTrackingSyncCaches();
                    say("Settings and collection restored.");
                }
                else say("Settings restored; this older backup has no collection data.");
            }
            else say("That backup could not be read.");
        }
        if (ImGui::BeginItemTooltip()) { ImGui::TextUnformatted(TR("Puts every setting and rule back to what it was at that moment.")); ImGui::EndTooltip(); }
        ImGui::SameLine();
        if (ConfirmButton("backup.delete", "Delete", "Delete for good?", true))
        {
            if (Settings::DeleteBackup(s_baks[s_bakSel].c_str())) { say("Backup deleted."); refresh(); }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        {
            const std::string stamp = Settings::NextBackupStamp();
            const bool over = Settings::BackupExists(stamp.c_str());
            if (ConfirmButton("backup.now", over ? "Back up again" : "Back up now", "Overwrite this minute's backup?", over))
            {
                if (SaveCollectionNow() && Settings::BackupNow()) { say(over ? "Backup replaced." : "Settings and collection backed up."); refresh(); }
                else say("The backup could not be written.");
            }
            if (ImGui::BeginItemTooltip()) { ImGui::Text(TR("Writes the settings as they are now, named %s."), Settings::BackupLabel(stamp.c_str()).c_str()); ImGui::EndTooltip(); }
        }
        ImGui::SameLine();
        if (ImGui::Button(TR("Export one-file backup")))
        {
            wchar_t file[MAX_PATH] = L"CrimsonQoL-backup.cqol";
            OPENFILENAMEW dlg{}; dlg.lStructSize = sizeof dlg; dlg.hwndOwner = nullptr; dlg.lpstrFile = file;
            dlg.nMaxFile = MAX_PATH; dlg.lpstrFilter = L"CrimsonQoL backup (*.cqol)\0*.cqol\0All files (*.*)\0*.*\0";
            dlg.nFilterIndex = 1; dlg.lpstrDefExt = L"cqol"; dlg.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT;
            if (SaveCollectionNow())
            {
                Settings::Save();
                if (GetSaveFileNameW(&dlg)) say(TR(Settings::ExportPortableBackup(file) ? "Portable backup exported." : "The portable backup could not be written."));
            }
            else say(TR("The collection could not be saved before export."));
        }
        ImGui::SameLine();
        if (ConfirmButton("backup.portable.import", TR("Import one-file backup"), TR("Replace current settings and collection?"), true))
        {
            wchar_t file[MAX_PATH] = L"";
            OPENFILENAMEW dlg{}; dlg.lStructSize = sizeof dlg; dlg.hwndOwner = nullptr; dlg.lpstrFile = file;
            dlg.nMaxFile = MAX_PATH; dlg.lpstrFilter = L"CrimsonQoL backup (*.cqol)\0*.cqol\0All files (*.*)\0*.*\0";
            dlg.nFilterIndex = 1; dlg.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
            if (GetOpenFileNameW(&dlg))
            {
                if (Settings::ImportPortableBackup(file)) { ReloadCollectionState(true); loot::ResetTrackingSyncCaches(); say(TR("Portable backup imported and restored.")); refresh(); }
                else say(TR("This file is not a valid CrimsonQoL backup, or it could not be restored."));
            }
        }

        if (s_said[0] && static_cast<LONG>(s_saidUntil - GetTickCount()) > 0) ImGui::TextColored(kGold, "%s", s_said);
        else if (Paths::DataDir().empty())
            ImGui::TextDisabled(TR("A backup is written when settings or collection data differ from the newest one. It includes your settings, collection marks, map pins, goals and saved routes; the last twelve are kept in MasterLooter.backups next to the plugin."));
        else
        {
            ImGui::TextDisabled(TR("A backup is written when settings or collection data differ from the newest one. It includes your settings, collection marks, map pins, goals and saved routes; the last twelve are kept. Backups, presets and a copy of MasterLooter.ini are kept in %s, where a mod manager reinstalling the plugin cannot reach them, and a missing MasterLooter.ini is put back from that copy at the next launch."),
                                Paths::DataDirUtf8().c_str());
            ImGui::PushID("datadir");
            if (ImGui::SmallButton(TR("Open folder"))) ShellExecuteW(nullptr, L"open", Paths::DataDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            ImGui::PopID();
        }
    }

    static void TabGeneral(Config& c)
    {
        bool dirty = false;
        DrawOperatingModeSection(c);
        DrawProfilesSection(c);
        ml::ui::Widgets::SectionCardBegin("gen_auto", TR("Automation"), nullptr, g_fontSub, g_scale);
        if (CfgToggle(TR("Auto-loot enabled"), &c.enabled,
                      "The engine scans around you and takes what the rules allow. Off means nothing is taken automatically; the burst key still works."))
        {
            dirty = true;
            LOG("[loot] auto-loot switched %s in the menu", c.enabled ? "on" : "off");
            State::Get().Notify(c.enabled ? TR("CrimsonQoL: auto-loot on") : TR("CrimsonQoL: auto-loot off"));
        }
        if (PrettyButton(TR("Loot everything in range now"), false, nullptr, 14.0f, 6.0f, 3.0f)) loot::RequestBurst();
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("gen_keys", TR("Keys"), nullptr, g_fontSub, g_scale);
        dirty |= KeyRow("Open and close this menu", c, 0,
                        "One key on its own. Ctrl and Alt combinations are never read, because these keys stay quiet while Ctrl or Alt is held.", true);
        dirty |= KeyRow("Auto-loot on / off", c, 1, nullptr, true);
        dirty |= KeyRow("Loot everything in range once", c, 2, nullptr, true);
        dirty |= KeyRow("Watch mode (menu stays up, you keep playing)", c, 3, nullptr, true);
        dirty |= KeyRow("Take goods that belong to someone, on / off", c, 4,
                        "Unbound until you set it. The game calls taking owned goods stealing and puts a bounty on you for it, so this is the switch you want on for a moment and off again, which is a poor fit for a menu.", true);
        dirty |= KeyRow("Mark nearby chest opened", c, 5, nullptr, false);
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("gen_lang", TR("Language"),
                                          TR("Choose the interface language or load a custom translation file."),
                                          g_fontSub, g_scale);
        {
            // The box follows the setting whenever something other than the box
            // changes it. Set only once, it kept the old code after a preset or
            // a backup loaded another language, and the button then wrote that
            // old code back over what was just restored.
            static char s_lang[16] = "";
            static std::string s_langSeen;
            static bool s_init = false;
            if (!s_init || c.language != s_langSeen)
            {
                s_init = true;
                s_langSeen = c.language;
                snprintf(s_lang, sizeof s_lang, "%s", c.language.c_str());
            }

            // The languages that ship with the mod are picked from a list by
            // their own names, since asking someone to type "zh-tw" to read
            // the menu in their own language is asking them to read the
            // English first.
            // The new language almost certainly needs characters the atlas was
            // not built with, so it is rebuilt before the next frame is drawn.
            auto pick = [&](const char* code) {
                snprintf(s_lang, sizeof s_lang, "%s", code);
                c.language = code;
                Text::Load(c.language.c_str());
                g_fontsDirty = true;
                Settings::MarkDirty();
            };
            const bool english = c.language.empty() || _stricmp(c.language.c_str(), "en") == 0;
            int nlangs = 0;
            const Text::Lang* langs = Text::BuiltIn(nlangs);
            // One dropdown, English first and the rest in the order of the
            // table. The closed box shows the language in use; a language
            // typed by hand that is not built in shows as its code, since
            // the mod has no name for it.
            const Text::Lang* cur = english ? nullptr : Text::Find(c.language.c_str());
            const char* preview = english ? TR("English") : cur ? cur->name : c.language.c_str();

            const float availW = std::max(220.0f * g_scale, ImGui::GetContentRegionAvail().x);
            const ImVec4 fieldBg(0.086f, 0.098f, 0.122f, 0.94f);
            const ImVec4 fieldHov(0.118f, 0.130f, 0.160f, 0.96f);
            const ImVec4 fieldAct(0.135f, 0.145f, 0.175f, 0.98f);
            const ImVec4 comboBtn(0.110f, 0.122f, 0.150f, 0.96f);
            const ImVec4 comboBtnHov(kGold.x, kGold.y, kGold.z, 0.24f);
            const ImVec4 comboBtnAct(kGold.x, kGold.y, kGold.z, 0.34f);
            const ImVec4 langBorder = ml::ui::Tokens::kHairline;

            const char* lblLang = TR("Interface language");
            const char* lblCode = TR("Custom code");
            const float fieldLabelW = std::ceil(std::max(ImGui::CalcTextSize(lblLang).x, ImGui::CalcTextSize(lblCode).x)) + 14.0f * g_scale;

            auto pushFieldStyle = [&]() {
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f * g_scale, 5.0f * g_scale));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.0f * g_scale);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f * g_scale);
                ImGui::PushStyleColor(ImGuiCol_FrameBg, fieldBg);
                ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, fieldHov);
                ImGui::PushStyleColor(ImGuiCol_FrameBgActive, fieldAct);
                ImGui::PushStyleColor(ImGuiCol_Button, comboBtn);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, comboBtnHov);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, comboBtnAct);
                ImGui::PushStyleColor(ImGuiCol_Border, langBorder);
            };
            auto popFieldStyle = []() {
                ImGui::PopStyleColor(7);
                ImGui::PopStyleVar(3);
            };

            // Row 1: Styled obsidian/gold language selector combo
            const float row1LocalX = ImGui::GetCursorPosX();
            pushFieldStyle();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ml::ui::Tokens::kMutedText, "%s", lblLang);
            ImGui::SameLine();
            ImGui::SetCursorPosX(row1LocalX + fieldLabelW);
            const float comboW = std::min(300.0f * g_scale, std::max(180.0f * g_scale, availW - fieldLabelW));
            ImGui::SetNextItemWidth(comboW);
            if (ImGui::BeginCombo("##builtin", preview, ImGuiComboFlags_HeightLarge))
            {
                if (ImGui::Selectable(TR("English"), english)) pick("");
                if (english) ImGui::SetItemDefaultFocus();
                for (int i = 0; i < nlangs; ++i)
                {
                    const bool on = _stricmp(c.language.c_str(), langs[i].code) == 0;
                    if (ImGui::Selectable(langs[i].name, on)) pick(langs[i].code);
                    if (on) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            popFieldStyle();

            ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));

            // Row 2: Custom language code input + aligned action buttons
            const float row2LocalX  = ImGui::GetCursorPosX();
            const float row2ScreenX = ImGui::GetCursorScreenPos().x;
            const float row2MaxX    = row2ScreenX + availW;
            pushFieldStyle();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ml::ui::Tokens::kMutedText, "%s", lblCode);
            ImGui::SameLine();
            ImGui::SetCursorPosX(row2LocalX + fieldLabelW);
            const float codeW = std::min(150.0f * g_scale, std::max(110.0f * g_scale, availW - fieldLabelW));
            ImGui::SetNextItemWidth(codeW);
            ImGui::InputTextWithHint("##lang", TR("blank for English"), s_lang, sizeof s_lang);
            popFieldStyle();

            const float btnGap = 8.0f * g_scale;
            const char* useLbl = TR("Use this language");
            const char* tplLbl = TR("Write translation template");
            const float useW = ImGui::CalcTextSize(useLbl).x + 24.0f * g_scale;
            const float tplW = ImGui::CalcTextSize(tplLbl).x + 24.0f * g_scale;

            if (row2MaxX - ImGui::GetItemRectMax().x >= useW + btnGap)
                ImGui::SameLine(0.0f, btnGap);
            else
                ImGui::SetCursorPosX(row2LocalX + fieldLabelW);
            if (PrettyButton(useLbl, false, nullptr, 12.0f, 5.0f, 3.0f, &langBorder))
            {
                c.language = s_lang;
                Text::Load(c.language.c_str());
                g_fontsDirty = true;
                Settings::MarkDirty();
            }

            if (row2MaxX - ImGui::GetItemRectMax().x >= tplW + btnGap)
                ImGui::SameLine(0.0f, btnGap);
            else
                ImGui::SetCursorPosX(row2LocalX + fieldLabelW);
            if (PrettyButton(tplLbl, false, nullptr, 12.0f, 5.0f, 3.0f, &langBorder))
                Text::WriteTemplate();
            if (ImGui::BeginItemTooltip())
            {
                ImGui::TextUnformatted(TR("Writes MasterLooter.template.txt beside the plugin, holding every line the menu has shown this session. "
                                          "Open every tab first, since a line only appears once it has been drawn. Translate the right-hand side of each "
                                          "record, save it as MasterLooter.<language>.txt, and put that language here."));
                ImGui::EndTooltip();
            }
            if (Text::Rejected())
            {
                ImGui::Dummy(ImVec2(0.0f, 3.0f * g_scale));
                ImGui::TextColored(kWarn, TR("%d line(s) were ignored: their %%d or %%s placeholders did not match the English, and using them would print the wrong values."), Text::Rejected());
            }
        }
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("gen_controller", nullptr, nullptr, g_fontSub, g_scale);
        {
            if (g_fontSub) ImGui::PushFont(g_fontSub);
            ImGui::TextColored(ml::ui::Tokens::kIvoryText, "%s", TR("Controller"));
            if (g_fontSub) ImGui::PopFont();
            Help(TR("Two buttons at once, never one: every single button already does something in this game. "
                    "The mod only reads the pad, so the game still sees both buttons. Pick a pair that does nothing together, "
                    "like the two shoulder buttons, or Back and a face button."));
            ImGui::TextColored(ml::ui::Tokens::kMutedText, "%s", TR("Configure optional controller shortcuts."));
            const float hdrW = std::max(160.0f * g_scale, ImGui::GetContentRegionAvail().x);
            const ImVec2 d0 = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddLine(d0, ImVec2(d0.x + hdrW, d0.y), IM_COL32(137, 145, 160, 44), 1.0f * g_scale);
            ImGui::Dummy(ImVec2(0.0f, 5.0f * g_scale));

            dirty |= PadRow("Open and close this menu", c.padMenu, 10, true);
            dirty |= PadRow("Auto-loot on / off", c.padToggle, 11, true);
            dirty |= PadRow("Loot everything in range once", c.padBurst, 12, true);
            dirty |= PadRow("Watch mode", c.padWatch, 13, true);
            dirty |= PadRow("Take owned goods on / off", c.padOwned, 14, false);
        }
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("gen_pace", TR("Pace"), nullptr, g_fontSub, g_scale);
        dirty |= ml::ui::Widgets::SliderIntUnit(TR("Scans per second"), &c.scansPerSec, 1, 30, "%d/s", nullptr, g_scale);
        Help(TR("How often the scene is read. The scan runs on its own thread; only the final take costs the game a fraction of a millisecond."));
        dirty |= ml::ui::Widgets::SliderIntUnit(TR("Objects per scan"), &c.perScan, 0, 64, "%d", TR("no limit"), g_scale);
        dirty |= ml::ui::Widgets::SliderIntUnit(TR("Objects per burst press"), &c.burstPerKey, 0, 64, "%d", TR("everything in range"), g_scale);
        dirty |= ml::ui::Widgets::SliderIntUnit(TR("Retry the same object after (ms)"), &c.retryAfterMs, 500, 30000, "%d ms", nullptr, g_scale);
        Help(TR("The game removes taken objects with a delay. This stops the same object being sent twice while it fades."));
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("gen_filters", TR("Filters & Safety"), nullptr, g_fontSub, g_scale);
        dirty |= CfgToggle(TR("Skip quest items"), &c.skipQuestItems,
                           "Items tagged quest are left alone, so puzzles and story pickups are not auto-taken. It reads the item's own tags, so it covers anything you pick up and every node whose contents the mod can name. Two things fall outside it. A node it cannot name is decided by the switch for its kind, because there is no item there to read a tag from. And skinning a carcass pays out without the mod ever seeing what arrived.");
        dirty |= CfgToggle(TR("Skip quest equipment"), &c.skipQuestGear,
                           "Tools and gear the game marks important that no shop will buy: the fertilizer and lubricant sprayers, the Kuku spears, the scout rings and necklaces. 251 items, nearly all with a list price of a single copper, and taking one off the floor early can put a quest step out of order.\n\nIt reads the two marks together, so an item carrying only one of them is not covered. The Field Sprayer is unsellable and not marked important, and still comes in.");
        dirty |= CfgToggle(TR("Skip items shops refuse to buy"), &c.skipNoSell);
        dirty |= ml::ui::Widgets::SliderIntUnit(TR("Minimum list price (copper)"), &c.minValueCopper, 0, 10000, "%d", TR("off"), g_scale, true);
        Help((std::string(TR("It reads the item's list price in the game data, and a shop pays less than that when you sell. Items with no list price are never filtered by it.")) + " " + TR("A floor set for a class on the Classes tab takes the place of this one for that class.")).c_str());
        dirty |= CfgToggle(TR("Take items the database cannot name"), &c.takeUnknownItems,
                           "Some world objects carry no readable item name. On: take them anyway. Off: leave them alone.\n\nThis covers loose items only. A pick-up the node table vouches for, such as a coin pile or a stack of gold bars, is taken whichever way this is set: the table naming the prefab is what identifies it, and the item inside it having no name is a separate question. Its own category switch still applies.");
        dirty |= CfgToggle(TR("Drop refused loot from bodies"), &c.dropRefused,
                           "Searching a body or a carcass hands over everything it holds, and the mod only sees it once it is in the bag. On: whatever of that your item rules, tags, classes or value floor refuse is put straight back on the ground beside you, through the same drop the game uses when you drop something yourself, one pile per stack. It covers the mod's own searches and the bodies a pet or a companion loots, whose refused items land beside you as well. A body you search yourself keeps what it paid. Money, documents, quest items and protected items stay in the bag.");
        dirty |= CfgToggle(TR("Leave living creatures alone"), &c.spareLiving,
                           "Skips anything attached to a creature that is still alive, such as the Abyss cells on a stone crab. Taking one kills the creature, which then does not count for a challenge and loses its own drops. Dead creatures are not affected, and Carcasses still skins them. Catching small animals has its own switch. Off lets the mod take them.");
        dirty |= CfgToggle(TR("Stop pets picking up loose items"), &c.stopPetLooting,
                           "The game asks before a pet takes an item lying on the ground, and this answers no. The pet walks past it and nothing needs deleting afterwards. Whether a mercenary asks the same question has not been tested.");
        dirty |= CfgToggle(TR("Stop pets looting bodies"), &c.stopPetBodies,
                           "The game asks separately before a pet loots a body, and this answers no. Turn on one of the two and not the other if you want a pet stripping corpses but not collecting loose items, or the other way round.");
        dirty |= CfgToggle(TR("Pets and companions follow the filters"), &c.petFilter,
                           (std::string(TR("A pet loots whatever it likes and the game has no switch for it. On: a pet is told no before it reaches for a loose item your item rules, tags, classes or value floor refuse, and whatever it takes from a body that your item rules, tags or classes refuse is deleted from the inventory as it lands, with a notice saying what went. Quest and protected items are never deleted, and nothing already in your bag is touched.")) + "\n\n" + TR("Nothing you pick up yourself is ever deleted, whether or not a pet or a mercenary is out.")).c_str());
        dirty |= CfgToggle(TR("Verbose log"), &c.debugLog);
        ml::ui::Widgets::SectionCardEnd(g_scale);
        if (dirty) Settings::MarkDirty();
    }

    static void TabNotices(Config& c)
    {
        bool cfgDirty = false;
        ml::ui::Widgets::SectionCardBegin("notices_hud", TR("On-screen notices"), nullptr, g_fontSub, g_scale);
        cfgDirty |= CfgToggle(TR("Show on-screen notices"), &c.showHud,
                              "Off hides the notices the mod puts on screen. Four still show because they need you: bag full, which has its own switch below; another loot mod being installed; the menu being in watch mode; and settings put back after MasterLooter.ini went missing.");
        cfgDirty |= CfgToggle(TR("Say so on screen when the bag stops taking things"), &c.notifyBagFull,
                              "How full the bag is is read from the bag itself, so the notice appears the moment it fills, whether or not you are looting. If those numbers ever stop making sense the mod falls back to watching what happens after a pick-up: three in a row that reach nothing raise the notice, and one landing clears it.");
        ml::ui::Widgets::SectionCardEnd(g_scale);
        if (cfgDirty) Settings::MarkDirty();

        RadarOptions opt = MapPins::GetOptions();
        bool changed = false;

        ml::ui::Widgets::SectionCardBegin("notices_discovery", TR("New collection discoveries"), nullptr, g_fontSub, g_scale);
        changed |= CfgToggle(TR("Show a popup when a new collection item is found"), &opt.discoveryToast);
        changed |= CfgToggle(TR("Notify when a collection category or set is completed"), &opt.milestoneAlerts,
                             "Choose which collection categories can show a discovery popup. This does not change the map pins or the collection progress.");

        const uint32_t all = (1u << static_cast<int>(ChecklistCat::Count)) - 1u;
        if (ml::ui::Widgets::FilterChip(TR("All categories"), opt.discoveryCategoryMask == all,
                                        ImGui::ColorConvertFloat4ToU32(kGold), g_scale, 10.0f, 4.5f))
        {
            opt.discoveryCategoryMask = all;
            changed = true;
        }
        ImGui::SameLine();
        if (ml::ui::Widgets::FilterChip(TR("Silence all categories"), opt.discoveryCategoryMask == 0,
                                        ImGui::ColorConvertFloat4ToU32(kGold), g_scale, 10.0f, 4.5f))
        {
            opt.discoveryCategoryMask = 0;
            changed = true;
        }
        if (ImGui::BeginTable("notice_categories", 2, ImGuiTableFlags_SizingStretchSame))
        {
            for (int i = 0; i < static_cast<int>(ChecklistCat::Count); ++i)
            {
                const ChecklistCat cat = static_cast<ChecklistCat>(i);
                const uint32_t bit = 1u << i;
                bool enabled = (opt.discoveryCategoryMask & bit) != 0;
                ImGui::TableNextColumn();
                ImGui::PushID(1200 + i);
                if (CfgToggle(TR(Checklist::CategoryName(cat)), &enabled))
                {
                    if (enabled) opt.discoveryCategoryMask |= bit;
                    else         opt.discoveryCategoryMask &= ~bit;
                    changed = true;
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }

        const char* corners[] = { TR("Top Left"), TR("Top Right"), TR("Bottom Left"), TR("Bottom Right") };
        ImGui::SetNextItemWidth(180.0f * g_scale);
        changed |= ImGui::Combo(TR("Popup Corner"), &opt.toastCorner, corners, 4);
        ml::ui::Widgets::SectionCardEnd(g_scale);

        if (changed) MapPins::SetOptions(opt);
    }

    static void TabAppearance()
    {
        RadarOptions opt = MapPins::GetOptions();
        bool changed = false;

        ml::ui::Widgets::SectionCardBegin("appearance_size", TR("Window size"), nullptr, g_fontSub, g_scale);
        static int pendingPercent = -1;
        static bool scaleDragging = false;
        const int savedPercent = static_cast<int>(std::lround(opt.menuScale * 100.0f));
        if (pendingPercent < 0 || !scaleDragging) pendingPercent = savedPercent;
        auto commitScale = [&] {
            pendingPercent = std::clamp(pendingPercent, 80, 125);
            opt.menuScale = static_cast<float>(pendingPercent) / 100.0f;
            ApplyUserAppearance(opt.menuScale, opt.menuPalette, true);
            changed = true;
            scaleDragging = false;
        };
        if (ImGui::ArrowButton("##size_down", ImGuiDir_Left))
        {
            pendingPercent = std::max(80, pendingPercent - 5);
            commitScale();
        }
        if (ImGui::BeginItemTooltip()) { ImGui::TextUnformatted(TR("Decrease interface size")); ImGui::EndTooltip(); }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(std::min(360.0f * g_scale, std::max(100.0f, ImGui::GetContentRegionAvail().x - 80.0f * g_scale)));
        const bool sliderChanged = ImGui::SliderInt("##interface_size", &pendingPercent, 80, 125, "%d%%");
        const bool sliderActive = ImGui::IsItemActive();
        const bool sliderReleased = ImGui::IsItemDeactivatedAfterEdit();
        scaleDragging = sliderActive;
        if (sliderReleased || (sliderChanged && !sliderActive)) commitScale();
        ImGui::SameLine();
        if (ImGui::ArrowButton("##size_up", ImGuiDir_Right))
        {
            pendingPercent = std::min(125, pendingPercent + 5);
            commitScale();
        }
        if (ImGui::BeginItemTooltip()) { ImGui::TextUnformatted(TR("Increase interface size")); ImGui::EndTooltip(); }
        Help(TR("Changes the collection window, text and controls immediately. The game resolution is not changed."));
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("appearance_font_size", TR("Font size"), nullptr, g_fontSub, g_scale);
        static int pendingFontPct = -1;
        static bool fontDragging = false;
        const int savedFontPct = static_cast<int>(std::lround(opt.fontScale * 100.0f));
        if (pendingFontPct < 0 || !fontDragging) pendingFontPct = savedFontPct;
        auto commitFontScale = [&] {
            pendingFontPct = std::clamp(pendingFontPct, 93, 113);
            opt.fontScale = static_cast<float>(pendingFontPct) / 100.0f;
            ApplyUserAppearance(opt.menuScale, opt.menuPalette, true, opt.fontScale, opt.cardScale);
            changed = true;
            fontDragging = false;
        };
        if (ImGui::ArrowButton("##font_down", ImGuiDir_Left))
        {
            pendingFontPct = std::max(93, pendingFontPct - 5);
            commitFontScale();
        }
        if (ImGui::BeginItemTooltip()) { ImGui::TextUnformatted(TR("Decrease font size")); ImGui::EndTooltip(); }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(std::min(360.0f * g_scale, std::max(100.0f, ImGui::GetContentRegionAvail().x - 80.0f * g_scale)));
        const bool fontSliderChanged = ImGui::SliderInt("##font_size", &pendingFontPct, 93, 113, "%d%%");
        const bool fontSliderActive = ImGui::IsItemActive();
        const bool fontSliderReleased = ImGui::IsItemDeactivatedAfterEdit();
        fontDragging = fontSliderActive;
        if (fontSliderReleased || (fontSliderChanged && !fontSliderActive)) commitFontScale();
        ImGui::SameLine();
        if (ImGui::ArrowButton("##font_up", ImGuiDir_Right))
        {
            pendingFontPct = std::min(113, pendingFontPct + 5);
            commitFontScale();
        }
        if (ImGui::BeginItemTooltip()) { ImGui::TextUnformatted(TR("Increase font size")); ImGui::EndTooltip(); }
        Help(TR("Changes the text size across the collection window immediately."));
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("appearance_card_size", TR("Card size"), nullptr, g_fontSub, g_scale);
        static int pendingCardPct = -1;
        static bool cardDragging = false;
        const int savedCardPct = static_cast<int>(std::lround(opt.cardScale * 100.0f));
        if (pendingCardPct < 0 || !cardDragging) pendingCardPct = savedCardPct;
        auto commitCardScale = [&] {
            pendingCardPct = std::clamp(pendingCardPct, 90, 110);
            opt.cardScale = static_cast<float>(pendingCardPct) / 100.0f;
            ApplyUserAppearance(opt.menuScale, opt.menuPalette, false, opt.fontScale, opt.cardScale);
            changed = true;
            cardDragging = false;
        };
        if (ImGui::ArrowButton("##card_down", ImGuiDir_Left))
        {
            pendingCardPct = std::max(90, pendingCardPct - 5);
            commitCardScale();
        }
        if (ImGui::BeginItemTooltip()) { ImGui::TextUnformatted(TR("Decrease card size")); ImGui::EndTooltip(); }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(std::min(360.0f * g_scale, std::max(100.0f, ImGui::GetContentRegionAvail().x - 80.0f * g_scale)));
        const bool cardSliderChanged = ImGui::SliderInt("##card_size", &pendingCardPct, 90, 110, "%d%%");
        const bool cardSliderActive = ImGui::IsItemActive();
        const bool cardSliderReleased = ImGui::IsItemDeactivatedAfterEdit();
        cardDragging = cardSliderActive;
        if (cardSliderReleased || (cardSliderChanged && !cardSliderActive)) commitCardScale();
        ImGui::SameLine();
        if (ImGui::ArrowButton("##card_up", ImGuiDir_Right))
        {
            pendingCardPct = std::min(110, pendingCardPct + 5);
            commitCardScale();
        }
        if (ImGui::BeginItemTooltip()) { ImGui::TextUnformatted(TR("Increase card size")); ImGui::EndTooltip(); }
        Help(TR("Changes the size of the cards in Grid mode immediately."));
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("appearance_palette", TR("Color palette"), nullptr, g_fontSub, g_scale);
        const char* palettes[] = {
            TR("Crimson and gold"), TR("Azure steel"), TR("Jade"),
            TR("Amethyst"), TR("Brass"), TR("Steel")
        };
        int palette = std::clamp(opt.menuPalette, 0, 5);
        ImGui::SetNextItemWidth(std::min(360.0f * g_scale, ImGui::GetContentRegionAvail().x));
        if (ImGui::Combo(TR("Accent colors"), &palette, palettes, 6))
        {
            opt.menuPalette = palette;
            ApplyUserAppearance(opt.menuScale, opt.menuPalette, false);
            changed = true;
        }
        Help(TR("Changes the highlight colors while keeping the dark background and item tier colors."));
        ml::ui::Widgets::SectionCardEnd(g_scale);

        if (changed) MapPins::SetOptions(opt);
    }

    static void TabClasses(Config& c);
    static void TabMultipliers(Config& c);

    static void TabLooting(Config& c)
    {
        bool dirty = false;

        // Top Quick Presets + Live Safety Badges strip
        {
            ImGui::TextColored(kGoldDim, "%s", TR("Quick Presets"));
            ImGui::SameLine(0.0f, 12.0f * g_scale);
            if (PrettyButton(TR("Safe"), false, nullptr, 12.0f, 4.5f, 5.0f))
            {
                c.lootOwned = false; c.skipQuestItems = true; c.skipQuestGear = true;
                c.pickUpItems = true; c.lootCorpses = true; c.searchBodies = true;
                c.gatherPlants = true; c.gatherCrops = true; c.gatherOre = true; c.gatherWood = true;
                c.gatherUnknown = false; c.catchInsects = false; c.catchFish = false; c.catchAnimals = false;
                c.lootContainers = false; c.lootDyes = false; c.lootFurniture = false;
                c.gatherVeins = false; c.drawWells = false;
                c.scanRange = 40.0f; c.lootRange = 20.0f; c.gatherRange = 20.0f; c.catchRange = 15.0f; c.corpseRange = 25.0f;
                dirty = true;
                State::Get().Notify(TR("Preset applied: Safe"));
            }
            ImGui::SameLine();
            if (PrettyButton(TR("Balanced"), false, nullptr, 12.0f, 4.5f, 3.0f))
            {
                c.lootOwned = false; c.skipQuestItems = true; c.skipQuestGear = true;
                c.pickUpItems = true; c.lootCorpses = true; c.searchBodies = true;
                c.gatherPlants = true; c.gatherCrops = true; c.gatherOre = true; c.gatherWood = true;
                c.gatherUnknown = false; c.catchInsects = true; c.catchFish = true; c.catchAnimals = true;
                c.lootContainers = false; c.lootDyes = false; c.lootFurniture = false;
                c.autoArm = true; c.gatherVeins = true; c.breakOre = true;
                c.scanRange = 80.0f; c.lootRange = 40.0f; c.gatherRange = 35.0f; c.catchRange = 25.0f; c.corpseRange = 40.0f;
                dirty = true;
                State::Get().Notify(TR("Preset applied: Balanced"));
            }
            ImGui::SameLine();
            if (PrettyButton(TR("Fast Farm"), false, nullptr, 12.0f, 4.5f, 5.0f))
            {
                c.lootOwned = false; c.skipQuestItems = true; c.skipQuestGear = true;
                c.pickUpItems = true; c.lootCorpses = true; c.searchBodies = true;
                c.gatherPlants = true; c.gatherCrops = true; c.gatherOre = true; c.gatherWood = true;
                c.catchInsects = true; c.catchFish = true; c.catchAnimals = true;
                c.autoArm = true; c.gatherVeins = true; c.breakOre = true;
                c.scanRange = 150.0f; c.lootRange = 75.0f; c.gatherRange = 65.0f; c.catchRange = 45.0f; c.corpseRange = 75.0f;
                dirty = true;
                State::Get().Notify(TR("Preset applied: Fast Farm"));
            }

            ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
            const float badgeMaxX = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
            ml::ui::Widgets::SafetyBadge(TR(!c.lootOwned ? "Anti-steal protection: Active" : "Anti-steal protection: Off"), !c.lootOwned, g_scale);
            const bool questSafe = (c.skipQuestItems && c.skipQuestGear);
            if (ImGui::GetItemRectMax().x + 210.0f * g_scale < badgeMaxX) ImGui::SameLine(0.0f, 8.0f * g_scale);
            ml::ui::Widgets::SafetyBadge(TR(questSafe ? "Quest items: Protected" : "Quest items: Exposed"), questSafe, g_scale);
            const bool petSafe = (c.petFilter || c.stopPetLooting);
            if (ImGui::GetItemRectMax().x + 190.0f * g_scale < badgeMaxX) ImGui::SameLine(0.0f, 8.0f * g_scale);
            ml::ui::Widgets::SafetyBadge(TR(petSafe ? "Pet rules: Active" : "Pet rules: Free"), petSafe, g_scale);
            ml::ui::Widgets::GradientDivider(g_scale, 4.0f);
        }

        ml::ui::Widgets::SectionCardBegin("loot_collect", TR("What to collect"), TR("Enable or restrict categories collected automatically in the world."), g_fontSub, g_scale);
        struct Toggle { const char* label; bool* value; const char* help; };
        const Toggle toggles[] = {
            { "Ground items",   &c.pickUpItems,    "Items lying in the world, including drops from enemies." },
            { "Carcasses",      &c.lootCorpses,    "Skinning the animals you kill, once per carcass. People go under Bodies. The mod never sees what skinning pays out before it lands, so your filters cannot stop it arriving. To have what they refuse put back on the ground, turn on Drop refused loot from bodies under General." },
            { "Bodies",         &c.searchBodies,   "Searching the people you kill, once per body. Animals go under Carcasses. What a search pays out arrives before your filters see it, the same as a carcass, and Drop refused loot from bodies under General puts back down what they refuse." },
            { "Plants",         &c.gatherPlants,   "Herb, flower and mushroom nodes, and the same lying on the ground, seeds included. Food crops have their own switch. To keep the herbs and leave the seeds, or the other way round, refuse the class on the Classes tab: herb and seed are separate there. That sorts what is lying on the ground item by item, and it reaches the node as well wherever the game says what the node holds: refuse herb and a herb patch is left alone. Plant nodes are a mixed lot, paying grain and crafting materials too, and for the ones the game does not describe this switch is the only control." },
            { "Crops",          &c.gatherCrops,    "Vegetables, fruit and grain: sweet potato, barley, cabbage, apples, grapes and the rest of the farmed and foraged food, on the plant or lying loose. These used to answer to Ground items, which is why turning Plants off still emptied a field: of the 72 collection sockets in the game, 44 are crops and only 28 are plants." },
            { "Ore and stone",  &c.gatherOre,      "Every rock: ore and stone chunks on the ground, veins, boulders, rubble piles and quarry stone. A vein is broken where it stands and its contents picked up off the floor, which is what your pickaxe does and what makes a better pickaxe worth carrying: the tool's Mining Yield Up applies to the drop, not to the node. Each vein is struck once and left alone until the game brings it back. Reaching for veins starts as far out as the scan can see, because they take seconds to answer where a bush takes a fraction of one.\n\nStone used to have a switch of its own and the split never held: the game files most quarry stone under mining, so turning Stone off left it arriving anyway. To keep the ore and leave the stone, refuse the class stone on the Classes tab. That covers Stone, Fine Stone, Flawless Stone and Stalactite, and every rock the game says holds nothing else is then left standing, the mine rocks and the stalactites included. A vein that also holds ore or a jewel is still broken, since refusing the stone is not refusing what sits beside it. Where the game describes a node not at all, it takes ore, jewels and stone all being refused before that one is passed over." },
            { "Wood",           &c.gatherWood,     "Timber and branches on the ground, and the nodes that yield them. What most of these hold is read out of the game data itself, so refusing the class wood on the Classes tab leaves the trees standing as well as the timber under them. Where the game says nothing about a node, this switch is the only control it has." },
            { "Unidentified nodes", &c.gatherUnknown, "Nodes the prefab table does not name and that have not yielded anything yet this session. Off (the default) leaves them alone. On makes the mod gather them to find out, which means a plant can be taken while Plants is off." },
            { "Insects",        &c.catchInsects,   "Butterflies, beetles, dragonflies, bees, spiders, scorpions, snails and the other small things the game files as insects. Species come from the creature table; a creature the table cannot name is only caught when every category it could belong to is on (a flyer could be a fish, an insect or a bird)." },
            { "Fish",           &c.catchFish,      "Fish, and whatever else you catch in the water: crabs, shrimp, squid, starfish and seahorses." },
            { "Small animals",  &c.catchAnimals,   "Rats, squirrels, birds, lizards, frogs and salamanders: anything else the game puts in the bag whole." },
            { "Containers",     &c.lootContainers, "Two things that hold things. The chests, crates and drop-set nodes you open, which rarely answer the loot event. And anything on the ground whose job is to hold something: bottles, jars, clay pots, waterskins, vases and the storage boxes you place. Off by default, and off means a shelf of pottery is left where it stands. Reward boxes are not covered, since those are loot in their own right and belong to Treasure and keepsakes on the Classes tab.\n\nWhat comes out of a chest is not checked against your filters. The game hands the contents over in one go and the mod never sees them as objects, so for those this switch is all or nothing." },
            { "Dyes",           &c.lootDyes,       "The 60 dyes, the ones you already know and the ones you do not. The game tags every dye as furniture too, but this switch is the one that decides them. Dyes on a shop shelf belong to the shopkeeper and are left alone unless Take goods that belong to someone is on. Off by default." },
            { "Furniture", &c.lootFurniture, "Tables, chairs, beds, carpets, lamps, candles, paintings, pots and the rest of a furnished room, whether you pick one up off the floor or take it from its own interaction node. Most of it has a list price of a copper or two, but the carpets and the luxury beds run to thousands, so turn this on before furnishing a house. Chests and the other things that hold something answer to Containers instead. Off by default." },
        };
        ImGui::TextDisabled("%s", TR("Species rules can be set on the Advanced -> Items tab."));
        Help("To leave one species alone, set what it becomes to never on the Items tab: Item_Tench, Item_Ricefish, Item_Iguana. The mod reads the creature's own row in the game's character table, so it knows which species it is looking at before it catches anything. A few unusual creatures still fall back to guessing from their model name and are caught by category only.");
        const int collectCols = (ImGui::GetContentRegionAvail().x >= 900.0f * g_scale) ? 3 : 2;
        if (ImGui::BeginTable("collect", collectCols, ImGuiTableFlags_SizingStretchSame))
        {
            for (const Toggle& t : toggles)
            {
                ImGui::TableNextColumn();
                ImGui::PushID(t.label);   // the English, so the id survives a language change
                std::string fullHelp = TR(t.help);
                if (t.value == &c.catchInsects || t.value == &c.catchFish || t.value == &c.catchAnimals)
                {
                    fullHelp += "\n\n";
                    fullHelp += TR("A creature the game gives no item of its own, such as a Firefly Colony, is judged by this switch and by the "
                                   "Classes tab, where a Firefly Colony counts as insect. No tag or item rule can reach it, because there is "
                                   "no item to check one against.");
                }
                dirty |= CfgToggle(TR(t.label), t.value, fullHelp.c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        {
            const loot::Status s = loot::GetStatus();
            ImGui::TextDisabled(TR("%d node kinds learned this session."), s.learned);
            Help("Nodes are named by the prefab they were placed from; anything that table misses is identified the first time it yields something. A node's type number changes between sessions, so nothing is remembered after you quit.");
            if (PrettyButton(TR("Forget"), false, nullptr, 10.0f, 3.5f, 3.0f)) loot::ForgetLearned();
            if (ImGui::BeginItemTooltip()) { ImGui::TextUnformatted(TR("Clears what this session worked out from your bag. Nodes named by the prefab table are unaffected.")); ImGui::EndTooltip(); }
        }
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("loot_ranges", TR("Ranges (metres)"), nullptr, g_fontSub, g_scale);
        dirty |= ml::ui::Widgets::SliderFloatUnit(TR("Scan radius"), &c.scanRange, 5.0f, 200.0f, "%.0f m", nullptr, g_scale);
        Help(TR("What enters the working list at all. The ranges below are clamped to it."));
        dirty |= ml::ui::Widgets::SliderFloatUnit(TR("Items on the ground"), &c.lootRange, 0.0f, 100.0f, "%.0f m", TR("no limit"), g_scale);
        dirty |= ml::ui::Widgets::SliderFloatUnit(TR("Gathering"), &c.gatherRange, 0.0f, 100.0f, "%.0f m", TR("no limit"), g_scale);
        dirty |= ml::ui::Widgets::SliderFloatUnit(TR("Catching"), &c.catchRange, 0.0f, 100.0f, "%.0f m", TR("no limit"), g_scale);
        dirty |= ml::ui::Widgets::SliderFloatUnit(TR("Carcasses and bodies"), &c.corpseRange, 0.0f, 100.0f, "%.0f m", TR("no limit"), g_scale);
        dirty |= ml::ui::Widgets::SliderFloatUnit(TR("Dead zone around you"), &c.minRange, 0.0f, 2.0f, "%.2f m", nullptr, g_scale);
        Help(TR("Objects closer than this are treated as your own equipment. A safety net; your gear is also recognised by other means."));
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("loot_nodes", TR("Reaching nodes"), nullptr, g_fontSub, g_scale);
        dirty |= CfgToggle(TR("Arm nodes ourselves"), &c.autoArm,
                           "The game fills a node's data only when it thinks you can reach it. Arming asks it to do that from a distance, which is also what lets an ore vein be harvested where it stands. Veins take several seconds to answer where a bush takes a fraction of one.");
        dirty |= ml::ui::Widgets::SliderFloatUnit(TR("Arming range"), &c.armRange, 0.0f, 60.0f, "%.0f m", TR("same as gathering"), g_scale);
        Help(TR("Arming ignores walls. Keep it short or you will gather through the wall of the next room. Ore is the exception and is always reached for at up to 25 m, because a vein takes seconds to answer and asking only once you are on top of it means it opens too late to be any use."));
        dirty |= CfgToggle(TR("Mine ore veins for you"), &c.gatherVeins,
                           "On, a vein is harvested where it stands and you never swing a pickaxe. Off, veins are left alone and only the chunks you knock loose are picked up. Needs arming, since asking the vein to open is the whole trick.");
        dirty |= CfgToggle(TR("Draw water from wells"), &c.drawWells,
                           "Winds the handle for you and takes what comes up, by driving the same state transitions the game drives when you hold the interact button. A well raises no loot event at all, so this is a replay of a captured sequence rather than the game being asked for anything. Off by default, because a well it gets wrong is a well left standing without its bucket.");
        dirty |= CfgToggle(TR("Break veins open rather than emptying them"), &c.breakOre,
                           "Breaking drives the game's own state machine at the vein, the swing landing and then the break, so the node spills its contents on the ground and disappears exactly as it does under a pickaxe. Emptying instead lifts the ore straight out and skips the drop entirely. Neither route pays your tool's Mining Yield Up, which the game only grants to a swing it counts as yours, so set the extra below to make up the difference. Each vein is struck once and then left alone until the game respawns it.");
        dirty |= ml::ui::Widgets::SliderIntUnit(TR("Extra ore per vein"), &c.oreBonus, 0, 10, "+%d", TR("off"), g_scale);
        Help(TR("The mod never swings a pickaxe. It drives the vein's own break sequence, and the game walks one drop row for that where a real swing walks two, so your mining tool's bonus pays nothing when the mod does the mining. This adds the missing ore back through the same drop path the game uses, so it is real ore spilled on the ground, not an item copied into your bag. Set it to what your tool pays by hand minus one: a drill that gives three by hand wants 2 here. It only applies to a vein this mod broke, so mining by hand is untouched and the two cannot stack."));
        dirty |= CfgToggle(TR("Arm mechanism containers too"), &c.armContainers,
                           "A well bucket and the like are never looted, but arming one makes the game offer its interaction so you can use it by hand.");
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("loot_own", TR("Ownership"), nullptr, g_fontSub, g_scale);
        dirty |= CfgToggle(TR("Take goods that belong to someone"), &c.lootOwned,
                           "Uses the game's own Take or Steal check; owned goods are skipped until it has been observed once.");
        if (c.lootOwned) ImGui::TextColored(kDanger, TR("The game treats this as stealing and will put a bounty on you."));
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("loot_pause", TR("Context Pauses"), nullptr, g_fontSub, g_scale);
        dirty |= CfgToggle(TR("Pause at camp or house"), &c.pauseAtHome,
                           "Suspends auto-loot while resting inside a camp, inn room or owned house so household props stay untouched.");
        dirty |= CfgToggle(TR("Pause while mounted"), &c.pauseMounted,
                           "Suspends auto-loot while riding a mount so world pickups do not interrupt galloping or combat.");
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("loot_smart_tier", TR("Collector & Tier Rules"), nullptr, g_fontSub, g_scale);
        {
            RadarOptions lopt = MapPins::GetOptions();
            bool loptChg = false;
            loptChg |= CfgToggle(TR("Collector Mode: auto-loot missing items"), &lopt.autoLootMissing,
                                 "Collects unowned collectibles, gear, books and recipes automatically even if their category is off (quests, theft and Never rules remain protected).");
            loptChg |= CfgToggle(TR("Loot only missing collection items"), &lopt.autoLootOnlyMissing,
                                 "Exclusive mode: auto-loots only missing collection items (skipping already-owned items and learned recipes, books or documents synced from your save), without needing to disable category switches. Pinned Goal ingredients are still collected when auto-loot goals is on, and coins follow your Currency rule. Quests, dev items, theft and explicit Never rules remain protected.");
            loptChg |= CfgToggle(TR("Skip loose Tier 1 gear"), &lopt.skipTier1Gear,
                                 "Leaves unstackable Tier 1 weapons, armor and accessories on the ground (explicit Always rules and Collector Mode still pick up missing ones).");
            const char* tierOpts[] = { TR("Off"), TR("Tier 2+ (Green)"), TR("Tier 3+ (Blue)"), TR("Tier 4+ (Purple)"), TR("Tier 5 (Gold)") };
            int tIdx = 0;
            if (lopt.alwaysLootMinTier == 2) tIdx = 1;
            else if (lopt.alwaysLootMinTier == 3) tIdx = 2;
            else if (lopt.alwaysLootMinTier == 4) tIdx = 3;
            else if (lopt.alwaysLootMinTier >= 5) tIdx = 4;
            ImGui::TextUnformatted(TR("Always loot Tier+"));
            ImGui::SameLine(210.0f * g_scale);
            ImGui::SetNextItemWidth(220.0f * g_scale);
            if (ImGui::Combo("##loot_min_tier", &tIdx, tierOpts, 5))
            {
                static const int kTierMap[5] = { 0, 2, 3, 4, 5 };
                lopt.alwaysLootMinTier = kTierMap[tIdx];
                loptChg = true;
            }
            if (ImGui::BeginItemTooltip())
            {
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
                ImGui::TextUnformatted(TR("Overrides class/value filters for items of this tier or higher (quests, theft and explicit Never rules remain protected)."));
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
            if (loptChg) MapPins::SetOptions(lopt);
        }
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("loot_capacity", TR("Inventory & Storage Capacity"),
                                          TR("Expand backpack and storage chest slots natively without altering saved expansion counts."),
                                          g_fontSub, g_scale);
        {
            auto capacitySlider = [&](const char* label, int* val, int minVal, const char* helpText) {
                const int prev = *val;
                if (ml::ui::Widgets::SliderIntUnit(TR(label), val, 0, 1460, "%d", TR("vanilla"), g_scale))
                {
                    if (*val > 0 && *val < minVal)
                        *val = (prev == 0) ? minVal : 0;
                    dirty = true;
                }
                Help(helpText);
            };
            capacitySlider("Backpack capacity (slots)", &c.bagMaxSlots, 240,
                           "Sets the native backpack slot capacity (240 to 1460, or 0 for vanilla). 1460 is the safe native physical limit of the engine for your save; lowering it takes effect on the next launch.");
            capacitySlider("Storage chests capacity (slots)", &c.storageMaxSlots, 100,
                           "Sets the native capacity of storage chests (100 to 1460, or 0 for vanilla), preserving fixed-size chests (Collectibles Chest 958, Bird Feed 50). 1460 is the safe native physical limit of the engine for your save; lowering it takes effect on the next launch.");
        }
        ml::ui::Widgets::SectionCardEnd(g_scale);

        DrawPresets();
        if (dirty) Settings::MarkDirty();

        ImGui::Spacing();
        if (ImGui::CollapsingHeader(TR("Classes & Item Groups")))
            TabClasses(c);
        if (ImGui::CollapsingHeader(TR("Gather Multipliers")))
            TabMultipliers(c);
    }

    // Named groups of classes, so a whole family can be switched with one click.
    struct ClassGroup { const char* name; const char* classes; const char* help; };
    static const ClassGroup kGroups[] = {
        { "Weapons and armor",   "weapon shield helm body-armor gloves boots cloak armor mask eyewear", "Player equipment." },
        { "Damaged gear",        "damaged-gear", "Worn gear that enemies drop as they die. Cheap and heavy, but plentiful." },
        { "Accessories",         "accessory necklace ring earring bag", "" },
        { "Abyss and Kuku",      "abyss-gear abyss-gear-box abyss-item kuku-power-core kuku-core kuku-pot-item kuku-pot kuku-currency stat-boost", "Abyss gear, Kuku pots and their parts." },
        { "Food and drink",      "food field-cooked drink elixir potion store-food honey meat seafood fruit vegetable grain cooking-basic", "" },
        { "Materials",           "ore jewel stone wood hide fabric bone crafting-material alchemy-material herb ingredient seed trade-good bait dye", "Ore, gems, stone, timber, hides, herbs, dyes, trade goods and other crafting input." },
        { "Creatures",           "insect fish animal amphibian", "Caught creatures, live or lying around; a creature the table can name follows its class rule. Crabs, shrimp and squid are seafood under Food and drink." },
        { "Ammunition",          "arrow ammo ammo-bundle bullet magic-bullet cannonball explosive", "" },
        { "Books and papers",    "book document note poster skill-poster bounty-notice treasure-map legendary-animal-report skill-book recipe-book recipe-food recipe-potion recipe-furniture recipe-abyss-gear recipe-armor recipe-vehicle", "" },
        { "Furniture and decor", "furniture household lamp light ornament painting flower-pot decoration cooking-facility storage container", "Household clutter and collectibles, most of it worthless." },
        { "Mounts and vehicles", "mount-gear mount-feed mount-utility pet-gear vehicle-part", "" },
        { "Treasure and keepsakes", "treasure sealed-artifact artifact keepsake currency chest", "Boss rewards, artifacts, memory items, coin pouches and reward chests." },
        { "Keys and tools",      "key key-item tool", "" },
    };

    // Every name in a group has to be a class the database knows, and five of
    // them were not: metal is nothing at all, and catalyst, goods, recipe and
    // gimmick are tags. A rule written under one of those names filters
    // nothing, and the Loot all button walks the database, so it could never
    // clear them: one click of a group off left the group reading mixed for the
    // rest of that install, with the square that Seth reported on 11 September
    // 2026 on Materials, Books and papers, and Keys and tools. Both walkers go
    // through here now and skip anything the database does not carry, so a name
    // that goes stale is ignored instead of jamming a checkbox.
    // Classes() is a vector of pairs, so this is the lookup it does not have.
    static bool KnownClass(const std::string& cls)
    {
        for (const auto& kv : ItemDb::Classes()) if (kv.first == cls) return true;
        return false;
    }

    static void ForEachClass(const ClassGroup& g, void (*fn)(const std::string&, void*), void* ctx)
    {
        std::string cls;
        for (const char* p = g.classes;; ++p)
        {
            if (*p && *p != ' ') { cls += *p; continue; }
            if (!cls.empty())
            {
                if (KnownClass(cls)) fn(cls, ctx);
                cls.clear();
            }
            if (!*p) break;
        }
    }

    // 1 all on, 0 all off, 2 mixed.
    static int GroupState(const Config& c, const ClassGroup& g)
    {
        struct Tally { const Config* c; int on, off; } t{ &c, 0, 0 };
        ForEachClass(g, [](const std::string& cls, void* p) {
            Tally& t = *static_cast<Tally*>(p);
            auto it = t.c->classRule.find(cls);
            ((it == t.c->classRule.end() || it->second != 0) ? t.on : t.off)++;
        }, &t);
        if (!t.on && !t.off) return 1;      // a group with nothing left in it
        return t.off == 0 ? 1 : t.on == 0 ? 0 : 2;
    }
    static void SetGroup(Config& c, const ClassGroup& g, bool loot)
    {
        struct Set { Config* c; bool loot; } s{ &c, loot };
        ForEachClass(g, [](const std::string& cls, void* p) {
            Set& s = *static_cast<Set*>(p);
            s.c->classRule[cls] = s.loot ? 1 : 0;
        }, &s);
    }

    // Said once, the first time the tab is drawn with the database loaded. A
    // stale name costs nothing now, but it means a group quietly covers less
    // than its tooltip claims, and nothing else would ever say so.
    static void CheckGroupNames()
    {
        static bool done = false;
        if (done || !ItemDb::Loaded()) return;
        done = true;
        std::string bad;
        for (const ClassGroup& g : kGroups)
        {
            std::string cls;
            for (const char* p = g.classes;; ++p)
            {
                if (*p && *p != ' ') { cls += *p; continue; }
                if (!cls.empty())
                {
                    if (!KnownClass(cls)) { bad += bad.empty() ? "" : ", "; bad += cls; }
                    cls.clear();
                }
                if (!*p) break;
            }
        }
        if (!bad.empty())
            LOG_ERR("[menu] the class groups name %s, which the item database does not carry, so those parts of a group "
                    "switch nothing.", bad.c_str());
    }

    static void TabClasses(Config& c)
    {
        CheckGroupNames();
        Section(TR("Groups"));
        ImGui::TextDisabled(TR("One click per family. The table below still sets single classes; a group shows a dash when only some of it is on."));
        if (ImGui::BeginTable("groups", 3, ImGuiTableFlags_SizingStretchSame))
        {
            for (const ClassGroup& g : kGroups)
            {
                ImGui::TableNextColumn();
                const int st = GroupState(c, g);
                bool v = st == 1;
                ImGui::PushID(g.name);
                std::string grpHelp = g.help[0] ? std::string(TR(g.help)) + "\n" + g.classes : std::string(g.classes);
                if (CfgToggle(TR(g.name), &v, grpHelp.c_str())) { SetGroup(c, g, st != 1); Settings::MarkDirty(); }
                ImGui::PopID();
            }
            // Cross-cutting switches that live on tags rather than classes.
            ImGui::TableNextColumn();
            auto mf = c.tagRule.find("memory-fragment"); auto gm = c.tagRule.find("gimmick");
            const bool mfOn = mf != c.tagRule.end() && mf->second > 0, gmOn = gm != c.tagRule.end() && gm->second > 0;
            bool prot = mfOn && gmOn;
            if (CfgToggle(TR("Memory chips and puzzle parts"), &prot,
                          "Protected by default: a memory chip starts a memory scene when taken, and a puzzle part breaks its puzzle. Turn on only if you want them auto-taken."))
            {
                if (prot) { c.tagRule["memory-fragment"] = 1; c.tagRule["gimmick"] = 1; }
                else { c.tagRule.erase("memory-fragment"); c.tagRule.erase("gimmick"); }
                Settings::MarkDirty();
            }
            ImGui::EndTable();
        }

        Section(TR("Classes"));
        static char filter[64] = "";
        ImGui::SetNextItemWidth(260 * g_scale);
        ImGui::InputTextWithHint("##classfilter", TR("filter classes"), filter, sizeof filter);
        ImGui::SameLine();
        if (ImGui::Button(TR("Loot all"))) { for (const auto& kv : ItemDb::Classes()) c.classRule[kv.first] = 1; Settings::MarkDirty(); }
        ImGui::SameLine();
        if (ImGui::Button(TR("Skip all"))) { for (const auto& kv : ItemDb::Classes()) c.classRule[kv.first] = 0; Settings::MarkDirty(); }
        if (!c.classFloor.empty())
        {
            ImGui::SameLine();
            if (ImGui::Button(TR("Clear floors"))) { c.classFloor.clear(); Settings::MarkDirty(); }
        }
        if (!c.classMult.empty())
        {
            ImGui::SameLine();
            if (ImGui::Button(TR("Clear multipliers"))) { c.classMult.clear(); Settings::MarkDirty(); }
        }
        ImGui::SameLine();
        ImGui::TextDisabled(TR("%d classes"), static_cast<int>(ItemDb::Classes().size()));

        const std::string f = Lower(filter);
        if (ImGui::BeginTable("classes", 4, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH, ImVec2(0, 320.0f * g_scale)))
        {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn(TR("Loot"), ImGuiTableColumnFlags_WidthFixed, 60 * g_scale);
            ImGui::TableSetupColumn(TR("Class"), ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn(TR("Items"), ImGuiTableColumnFlags_WidthFixed, 70 * g_scale);
            ImGui::TableSetupColumn(TR("Floor"), ImGuiTableColumnFlags_WidthFixed, 90 * g_scale);
            ImGui::TableHeadersRow();
            for (const auto& kv : ItemDb::Classes())
            {
                if (!Contains(kv.first, f)) continue;
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                auto it = c.classRule.find(kv.first);
                bool loot = (it == c.classRule.end()) || it->second != 0;
                ImGui::PushID(kv.first.c_str());
                if (ml::ui::Widgets::Toggle("##loot", &loot, nullptr, g_scale, 44.0f * g_scale)) { c.classRule[kv.first] = loot ? 1 : 0; Settings::MarkDirty(); }
                ImGui::PopID();
                ImGui::TableSetColumnIndex(1);
                if (kv.first == "dev") ImGui::TextDisabled(TR("%s (never looted)"), kv.first.c_str());
                else ImGui::TextUnformatted(kv.first.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%d", kv.second);
                ImGui::TableSetColumnIndex(3);
                auto fl = c.classFloor.find(kv.first);
                int floor = fl == c.classFloor.end() ? 0 : fl->second;
                ImGui::PushID(kv.first.c_str());
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::DragInt("##floor", &floor, 5.0f, 0, 100000, floor ? "%d" : (c.minValueCopper ? TR("general") : TR("off")), ImGuiSliderFlags_AlwaysClamp))
                {
                    if (floor > 0) c.classFloor[kv.first] = floor; else c.classFloor.erase(kv.first);
                    Settings::MarkDirty();
                }
                if (ImGui::BeginItemTooltip()) { ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f); ImGui::TextUnformatted(TR("Items of this class with a list price under this many copper are skipped, in place of Minimum list price on the General tab. Drag it, or Ctrl+click to type a number. At 0 the class follows the General tab.")); ImGui::PopTextWrapPos(); ImGui::EndTooltip(); }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }

    static void TabMultipliers(Config& c)
    {
        ml::ui::Widgets::SectionCardBegin("mult_hdr", TR("Gather Multipliers"), nullptr, g_fontSub, g_scale);
        if (!ml::loot::hooks::ClassMultipliersHooked())
        {
            ImGui::TextColored(kWarn, "%s", TR("Multipliers are saved immediately; restart the game once for new gather hooks to activate."));
        }
        else
        {
            ImGui::TextDisabled("%s", TR("Multiplies drops from gather nodes and veins worked by Auto-Loot via the game's own drop count (never hand gathers or bodies)."));
        }
        ImGui::Spacing();
        const int presetVals[4] = { 1, 2, 3, 5 };
        const char* presetLbls[4] = { "1x Reset", "2x Balanced", "3x Farm", "5x Turbo" };
        static const char* kCoreGatherClasses[] = {
            "ore", "jewel", "stone", "herb", "wood", "hide", "fabric", "bone",
            "crafting-material", "alchemy-material", "grain", "vegetable", "fruit", "honey", "seed"
        };
        for (int pi = 0; pi < 4; ++pi)
        {
            if (pi > 0) ImGui::SameLine();
            const ImVec4 pCol = (pi == 0) ? ImVec4(0.35f, 0.16f, 0.16f, 0.92f) : ImVec4(0.42f, 0.31f, 0.14f, 0.94f);
            if (PrettyButton(TR(presetLbls[pi]), false, &pCol, 12.0f, 5.0f, 4.0f))
            {
                if (presetVals[pi] <= 1)
                {
                    c.classMult.clear();
                }
                else
                {
                    for (const char* kc : kCoreGatherClasses)
                        c.classMult[kc] = presetVals[pi];
                }
                Settings::MarkDirty();
            }
        }
        ml::ui::Widgets::SectionCardEnd(g_scale);

        struct MultGroupSpec { const char* title; const char* classes[6]; };
        auto classLabel = [](const char* cls) -> const char* {
            if (strcmp(cls, "ore") == 0) return "Ore";
            if (strcmp(cls, "jewel") == 0) return "Gems";
            if (strcmp(cls, "stone") == 0) return "Stone";
            if (strcmp(cls, "herb") == 0) return "Herbs";
            if (strcmp(cls, "wood") == 0) return "Wood";
            if (strcmp(cls, "hide") == 0) return "Hide";
            if (strcmp(cls, "fabric") == 0) return "Fabric";
            if (strcmp(cls, "bone") == 0) return "Bone";
            if (strcmp(cls, "crafting-material") == 0) return "Crafting material";
            if (strcmp(cls, "alchemy-material") == 0) return "Alchemy material";
            if (strcmp(cls, "grain") == 0) return "Grain";
            if (strcmp(cls, "vegetable") == 0) return "Vegetables";
            if (strcmp(cls, "fruit") == 0) return "Fruit";
            if (strcmp(cls, "honey") == 0) return "Honey";
            if (strcmp(cls, "seed") == 0) return "Seeds";
            if (strcmp(cls, "meat") == 0) return "Meat";
            if (strcmp(cls, "seafood") == 0) return "Seafood";
            if (strcmp(cls, "ingredient") == 0) return "Ingredients";
            return cls;
        };
        static const MultGroupSpec kMultGroups[] = {
            { "Mining & Gems",      { "ore", "jewel", "stone", nullptr, nullptr, nullptr } },
            { "Herbs & Alchemy",    { "herb", "alchemy-material", "seed", "honey", nullptr, nullptr } },
            { "Timber & Crafting",  { "wood", "crafting-material", "hide", "fabric", "bone", nullptr } },
            { "Crops & Provisions", { "grain", "vegetable", "fruit", "meat", "seafood", "ingredient" } }
        };

        for (size_t gi = 0; gi < sizeof(kMultGroups) / sizeof(kMultGroups[0]); ++gi)
        {
            const auto& grp = kMultGroups[gi];
            char cid[32];
            snprintf(cid, sizeof cid, "mult_grp_%zu", gi);
            ml::ui::Widgets::SectionCardBegin(cid, TR(grp.title), nullptr, g_fontSub, g_scale);
            for (int ci = 0; ci < 6 && grp.classes[ci]; ++ci)
            {
                const char* cls = grp.classes[ci];
                auto mi = c.classMult.find(cls);
                int mult = (mi == c.classMult.end()) ? 1 : mi->second;
                char uid[96];
                snprintf(uid, sizeof uid, "%s##mg_%zu_%d", TR(classLabel(cls)), gi, ci);
                if (ml::ui::Widgets::SliderIntUnit(uid, &mult, 1, 10, "x%d", TR("1x (off)"), g_scale))
                {
                    if (mult > 1) c.classMult[cls] = mult;
                    else          c.classMult.erase(cls);
                    Settings::MarkDirty();
                }
            }
            ml::ui::Widgets::SectionCardEnd(g_scale);
        }
    }

    static void TabTags(Config& c)
    {
        static char filter[64] = "";
        ImGui::SetNextItemWidth(260 * g_scale);
        ImGui::InputTextWithHint("##tagfilter", TR("filter tags"), filter, sizeof filter);
        ImGui::SameLine();
        if (ImGui::Button(TR("Reset all tags"))) { c.tagRule.clear(); Settings::MarkDirty(); }
        ImGui::SameLine();
        ImGui::TextDisabled(TR("always beats the class rule; never beats always"));

        const std::string f = Lower(filter);
        if (ImGui::BeginTable("tags", 3, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH, ImVec2(0, 280.0f * g_scale)))
        {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn(TR("Tag"), ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn(TR("Items"), ImGuiTableColumnFlags_WidthFixed, 70 * g_scale);
            ImGui::TableSetupColumn(TR("Rule"), ImGuiTableColumnFlags_WidthFixed, 260 * g_scale);
            ImGui::TableHeadersRow();
            for (const auto& kv : ItemDb::Tags())
            {
                if (!Contains(kv.first, f)) continue;
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                auto it = c.tagRule.find(kv.first);
                const int cur = it == c.tagRule.end() ? 0 : it->second;
                if (cur) ImGui::TextColored(Accent(), "%s", kv.first.c_str()); else ImGui::TextUnformatted(kv.first.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%d", kv.second);
                ImGui::TableSetColumnIndex(2);
                int v = cur;
                if (TriState(kv.first.c_str(), v)) { if (v == 0) c.tagRule.erase(kv.first); else c.tagRule[kv.first] = v; Settings::MarkDirty(); }
            }
            ImGui::EndTable();
        }
    }

    static void TabItems(Config& c)
    {
        static char query[96] = "";
        ImGui::SetNextItemWidth(360 * g_scale);
        ImGui::InputTextWithHint("##itemsearch", TR("search item name or key (3+ letters)"), query, sizeof query);
        ImGui::SameLine();
        if (ImGui::Button(TR("Clear overrides"))) { c.itemRule.clear(); Settings::MarkDirty(); }
        ImGui::SameLine();
        ImGui::TextDisabled(TR("%d overrides"), static_cast<int>(c.itemRule.size()));

        const std::string q = Lower(query);
        std::vector<const Item*> rows;
        if (q.size() >= 3)
        {
            for (const Item& it : ItemDb::All())
                if (Contains(it.name, q) || Contains(Checklist::PtBrName(it.key), q) ||
                    Contains(it.stringKey, q) || it.klass == q) { rows.push_back(&it); if (rows.size() >= 250) break; }
        }
        else
        {
            for (const auto& kv : c.itemRule) if (const Item* it = ItemDb::Find(kv.first)) rows.push_back(it);
        }
        if (q.size() < 3) ImGui::TextDisabled(TR("Showing current overrides. Type to search all %d items."), ItemDb::Count());
        else
        {
            // Two strings rather than a plural suffix pasted in, so a
            // translation can word each one.
            const char* cap = rows.size() >= 250 ? TR(" (first 250)") : "";
            if (rows.size() == 1) ImGui::TextDisabled(TR("1 match%s"), cap);
            else                  ImGui::TextDisabled(TR("%d matches%s"), static_cast<int>(rows.size()), cap);
        }

        if (rows.empty())
        {
            ImGui::Spacing();
            ImGui::TextDisabled("%s", q.size() < 3
                ? TR("No item overrides yet. Search by Portuguese or English name to set one.")
                : TR("No matching items. Try a Portuguese or English name, item key, or class."));
        }
        else if (ImGui::BeginTable("items", 5, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH, ImVec2(0, 300.0f * g_scale)))
        {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn(TR("Item"), ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn(TR("Class"), ImGuiTableColumnFlags_WidthFixed, 120 * g_scale);
            ImGui::TableSetupColumn(TR("List price"), ImGuiTableColumnFlags_WidthFixed, 80 * g_scale);
            ImGui::TableSetupColumn(TR("Verdict"), ImGuiTableColumnFlags_WidthFixed, 170 * g_scale);
            ImGui::TableSetupColumn(TR("Override"), ImGuiTableColumnFlags_WidthFixed, 260 * g_scale);
            ImGui::TableHeadersRow();
            for (const Item* it : rows)
            {
                ImGui::TableNextRow();
                ImGui::PushID(static_cast<int>(it->key));
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(it->Label());
                if (ImGui::BeginItemTooltip()) { ImGui::Text(TR("%s (key %u, row %d, tier %d)"), it->stringKey.c_str(), it->key, it->row, it->tier); ImGui::TextWrapped("%s", it->tags.c_str()); ImGui::EndTooltip(); }
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(it->klass.c_str());
                ImGui::TableSetColumnIndex(2);
                if (it->value >= 0) ImGui::Text(TR("%lld"), it->value); else ImGui::TextDisabled("-");
                ImGui::TableSetColumnIndex(3);
                const Rules::Verdict v = Rules::Decide(*it, c);
                if (v.loot) ImGui::TextColored(kGood, TR("loot: %s"), v.rule); else ImGui::TextColored(kWarn, TR("skip: %s"), v.rule);
                if (!v.detail.empty() && ImGui::BeginItemTooltip()) { ImGui::TextUnformatted(v.detail.c_str()); ImGui::EndTooltip(); }
                ImGui::TableSetColumnIndex(4);
                auto ov = c.itemRule.find(it->key);
                int cur = ov == c.itemRule.end() ? 0 : ov->second;
                if (TriState("ov", cur)) { if (cur == 0) c.itemRule.erase(it->key); else c.itemRule[it->key] = cur; Settings::MarkDirty(); }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }

    static ImU32 PinColor(PinKind k, bool missingHighlight)
    {
        if (missingHighlight) return ImGui::ColorConvertFloat4ToU32(kGold);
        switch (k)
        {
        case PinKind::Chest:       return IM_COL32(235, 130,  60, 255);
        case PinKind::Resource:    return IM_COL32(125, 200, 120, 255);
        case PinKind::Creature:    return IM_COL32(215,  90,  95, 255);
        case PinKind::Collectible: return IM_COL32(230, 195,  90, 255);
        case PinKind::Custom:
        default:                   return IM_COL32(120, 190, 235, 255);
        }
    }

    static ImU32 TierColor(int tier)
    {
        switch (tier)
        {
        case 1:  return IM_COL32(154, 150, 142, 255); // Tier 1: Warm Gray
        case 2:  return IM_COL32(110, 184, 138, 255); // Tier 2: High-contrast Sage (#6EB88A)
        case 3:  return IM_COL32( 94, 164, 226, 255); // Tier 3: Blue
        case 4:  return IM_COL32(182, 130, 224, 255); // Tier 4: Purple
        case 5:  return IM_COL32(216, 185, 121, 255); // Tier 5: Legendary Gold
        default: return tier >= 6 ? IM_COL32(232, 116, 154, 255) : IM_COL32(154, 150, 142, 255); // Tier 6+: Luminous Magenta (#E8749A)
        }
    }

    static ImU32 TierTintAlpha(int tier, int alpha)
    {
        const ImU32 c = TierColor(tier);
        return (c & 0x00FFFFFFu) | (static_cast<ImU32>(std::clamp(alpha, 0, 255)) << 24);
    }

    static int CategorySigilType(ChecklistCat cat)
    {
        switch (cat)
        {
        case ChecklistCat::Gear:       return ml::ui::Sigil::Weapon;
        case ChecklistCat::Lore:       return ml::ui::Sigil::Lore;
        case ChecklistCat::MountsPets: return ml::ui::Sigil::MountsPets;
        case ChecklistCat::Housing:    return ml::ui::Sigil::Housing;
        case ChecklistCat::Cooking:    return ml::ui::Sigil::Cooking;
        case ChecklistCat::Materials:  return ml::ui::Sigil::Materials;
        case ChecklistCat::Abyss:
        case ChecklistCat::Ships:
        case ChecklistCat::Keys:
        case ChecklistCat::AbyssGear:
        default:
            return ml::ui::Sigil::None;
        }
    }

    static int ItemSigilType(const Item& it)
    {
        const ChecklistCat cat = Checklist::CategoryOf(it);
        if (cat == ChecklistCat::Gear)
        {
            const int sub = Checklist::SubCategoryOf(it);
            if (sub == 1) return ml::ui::Sigil::Weapon;               // Weapons & ammo
            if (sub == 0 || sub == 2) return ml::ui::Sigil::Armor;    // Armor & shields
            if (sub == 3) return ml::ui::Sigil::Accessory;            // Accessories
            // Damaged gear (sub == 4): match underlying piece type
            if (it.HasTag("weapon") || it.HasTag("ammo") || it.HasTag("ammo-bundle") ||
                it.HasTag("arrow") || it.HasTag("bullet"))
                return ml::ui::Sigil::Weapon;
            if (it.HasTag("accessory") || it.HasTag("earring") || it.HasTag("necklace") ||
                it.HasTag("ring") || it.HasTag("eyewear"))
                return ml::ui::Sigil::Accessory;
            return ml::ui::Sigil::Armor;
        }
        return CategorySigilType(cat);
    }

    static const char* TierNameKey(int tier)
    {
        switch (tier)
        {
        case 1:  return "Common";
        case 2:  return "Uncommon";
        case 3:  return "Rare";
        case 4:  return "Epic";
        default: return tier > 4 ? "Legendary" : "Common";
        }
    }

    static void DrawBackdropGlow(ImDrawList* dl, ImVec2 p0, ImVec2 p1)
    {
        // Keep the painted surface inside the same rounded silhouette as the child window.
        dl->AddRectFilled(p0, p1, IM_COL32(14, 15, 17, 250), 6.0f * g_scale);

        const float w = p1.x - p0.x, h = p1.y - p0.y;
        // Keep the motif in the lower-right margin, where it stays behind less
        // text, and let the child window clip most of the rings out of view.
        const float rMax = std::min(w, h) * 0.32f;
        const ImVec2 orn(p1.x - rMax * 0.12f, p1.y + rMax * 0.58f);
        dl->AddCircle(orn, rMax, IM_COL32(178, 155, 115, 9), 52, 1.1f);      // #B29B73
        dl->AddCircle(orn, rMax * 0.58f, IM_COL32(118, 16, 20, 6), 36, 1.0f); // #761014
    }

    static void DrawArcRing(ImDrawList* dl, ImVec2 c, float r, float frac, ImU32 bgCol, ImU32 fgCol, float thick)
    {
        dl->AddCircle(c, r, bgCol, 40, thick);
        if (frac <= 0.001f) return;
        constexpr float kPi = 3.14159265f;
        const float a0 = -kPi * 0.5f;
        const float a1 = a0 + std::clamp(frac, 0.0f, 1.0f) * kPi * 2.0f;
        dl->PathClear();
        dl->PathArcTo(c, r, a0, a1, 36);
        dl->PathStroke(fgCol, ImDrawFlags_None, thick);
    }

    static void DrawCheckBadge(ImDrawList* dl, ImVec2 center, float r, bool owned, bool pinned, float alpha = 1.0f)
    {
        dl->AddCircleFilled(ImVec2(center.x + 1.0f * g_scale, center.y + 1.5f * g_scale), r + 1.2f * g_scale,
                            ScaleColorAlpha(IM_COL32(0, 0, 0, 140), alpha), 20);
        if (owned)
        {
            dl->AddCircleFilled(center, r, ScaleColorAlpha(IM_COL32(46, 165, 78, 255), alpha));
            dl->AddCircle(center, r, ScaleColorAlpha(IM_COL32(230, 210, 145, 245), alpha), 20, 1.5f * g_scale);
            dl->AddLine(ImVec2(center.x - r * 0.44f, center.y + r * 0.04f),
                        ImVec2(center.x - r * 0.10f, center.y + r * 0.36f), ScaleColorAlpha(IM_COL32(255, 255, 255, 255), alpha), 2.1f * g_scale);
            dl->AddLine(ImVec2(center.x - r * 0.10f, center.y + r * 0.36f),
                        ImVec2(center.x + r * 0.46f, center.y - r * 0.32f), ScaleColorAlpha(IM_COL32(255, 255, 255, 255), alpha), 2.1f * g_scale);
        }
        else if (pinned)
        {
            dl->AddCircleFilled(center, r, ScaleColorAlpha(IM_COL32(185, 38, 42, 255), alpha));
            dl->AddCircle(center, r, ScaleColorAlpha(IM_COL32(245, 208, 140, 240), alpha), 20, 1.4f * g_scale);
            dl->AddCircleFilled(ImVec2(center.x, center.y - r * 0.12f), r * 0.30f, ScaleColorAlpha(IM_COL32(255, 242, 226, 255), alpha));
            dl->AddTriangleFilled(ImVec2(center.x - r * 0.25f, center.y), ImVec2(center.x + r * 0.25f, center.y),
                                  ImVec2(center.x, center.y + r * 0.48f), ScaleColorAlpha(IM_COL32(255, 242, 226, 255), alpha));
        }
        else
        {
            dl->AddCircleFilled(center, r, ScaleColorAlpha(IM_COL32(22, 19, 16, 225), alpha));
            dl->AddCircle(center, r * 0.86f, Vec4AlphaU32(kGoldDim, alpha), 20, 1.5f * g_scale);
        }
    }

    static void DrawTeardropPin(ImDrawList* dl, ImVec2 tip, float r, ImU32 col, bool active)
    {
        const ImVec2 head(tip.x, tip.y - r * 1.65f);
        if (active)
        {
            dl->AddCircle(tip, r * 1.4f, IM_COL32(230, 190, 90, 110), 24, 1.2f);
            dl->AddCircle(tip, r * 2.1f, IM_COL32(230, 190, 90, 55), 24, 1.0f);
        }
        dl->AddTriangleFilled(ImVec2(head.x - r * 0.86f, head.y + r * 0.35f),
                              ImVec2(head.x + r * 0.86f, head.y + r * 0.35f), tip, col);
        dl->AddCircleFilled(head, r, col, 24);
        dl->AddCircle(head, r, IM_COL32(248, 240, 226, 230), 24, active ? 1.8f : 1.2f);
        dl->AddCircleFilled(head, r * 0.62f, IM_COL32(28, 22, 19, 235), 20);
        dl->AddCircleFilled(head, r * 0.28f, active ? ImGui::ColorConvertFloat4ToU32(kGold) : IM_COL32(245, 230, 200, 240), 14);
    }

    static void DrawMiniPin(ImDrawList* dl, ImVec2 c, float s, ImU32 col)
    {
        const ImVec2 h(c.x, c.y - s * 0.34f);
        dl->AddCircle(h, s * 0.22f, col, 14, 1.4f);
        dl->AddLine(ImVec2(c.x, c.y - s * 0.10f), ImVec2(c.x, c.y + s * 0.28f), col, 1.4f);
        dl->AddQuad(ImVec2(c.x - s * 0.36f, c.y + s * 0.10f), ImVec2(c.x + s * 0.36f, c.y + s * 0.10f),
                    ImVec2(c.x + s * 0.52f, c.y + s * 0.44f), ImVec2(c.x - s * 0.52f, c.y + s * 0.44f), col, 1.3f);
    }

    static void DrawMiniTarget(ImDrawList* dl, ImVec2 c, float s, ImU32 col)
    {
        dl->AddCircle(c, s * 0.48f, col, 18, 1.5f);
        dl->AddCircleFilled(c, s * 0.20f, col, 14);
    }

    static void DrawMiniChest(ImDrawList* dl, ImVec2 c, float s, ImU32 col)
    {
        const ImVec2 b0(c.x - s * 0.48f, c.y - s * 0.34f), b1(c.x + s * 0.48f, c.y + s * 0.36f);
        dl->AddRectFilled(b0, b1, col, 2.5f);
        dl->AddLine(ImVec2(b0.x, c.y - s * 0.04f), ImVec2(b1.x, c.y - s * 0.04f), IM_COL32(24, 20, 17, 235), 1.6f);
        dl->AddRectFilled(ImVec2(c.x - s * 0.11f, c.y - s * 0.14f), ImVec2(c.x + s * 0.11f, c.y + s * 0.08f), IM_COL32(24, 20, 17, 235), 1.0f);
    }

    static void DrawDottedLine(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col, float step = 9.0f)
    {
        const float dx = b.x - a.x, dy = b.y - a.y;
        const float len = std::sqrt(dx * dx + dy * dy);
        if (len < 2.0f) return;
        const int n = static_cast<int>(len / step);
        for (int i = 0; i <= n; ++i)
        {
            const float t = static_cast<float>(i) / std::max(1, n);
            dl->AddCircleFilled(ImVec2(a.x + dx * t, a.y + dy * t), 1.8f, col);
        }
    }

    static void DrawCategoryEmblem(ImDrawList* dl, ImVec2 c, float r, ChecklistCat cat, ImU32 col, const Item* it = nullptr)
    {
        const ImU32 hi = IM_COL32(250, 232, 185, 220);
        // Sub-specialization inside Gear if item provided
        if (cat == ChecklistCat::Gear && it)
        {
            if (it->HasTag("shield"))
            {
                dl->AddQuadFilled(ImVec2(c.x - r * 0.52f, c.y - r * 0.55f), ImVec2(c.x + r * 0.52f, c.y - r * 0.55f),
                                  ImVec2(c.x + r * 0.40f, c.y + r * 0.20f), ImVec2(c.x - r * 0.40f, c.y + r * 0.20f), col);
                dl->AddTriangleFilled(ImVec2(c.x - r * 0.40f, c.y + r * 0.19f), ImVec2(c.x + r * 0.40f, c.y + r * 0.19f),
                                      ImVec2(c.x, c.y + r * 0.65f), col);
                dl->AddLine(ImVec2(c.x, c.y - r * 0.48f), ImVec2(c.x, c.y + r * 0.52f), hi, 1.5f);
                return;
            }
            if (it->HasTag("armor") || it->HasTag("body-armor") || it->HasTag("helm") || it->HasTag("boots") || it->HasTag("gloves"))
            {
                dl->AddQuadFilled(ImVec2(c.x - r * 0.48f, c.y - r * 0.46f), ImVec2(c.x + r * 0.48f, c.y - r * 0.46f),
                                  ImVec2(c.x + r * 0.34f, c.y + r * 0.50f), ImVec2(c.x - r * 0.34f, c.y + r * 0.50f), col);
                dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.46f), r * 0.20f, IM_COL32(18, 15, 13, 255));
                dl->AddLine(ImVec2(c.x - r * 0.32f, c.y - r * 0.08f), ImVec2(c.x + r * 0.32f, c.y - r * 0.08f), hi, 1.5f);
                return;
            }
            if (it->HasTag("ring") || it->HasTag("necklace") || it->HasTag("earring"))
            {
                dl->AddCircle(ImVec2(c.x, c.y + r * 0.10f), r * 0.42f, col, 22, 2.8f);
                dl->AddQuadFilled(ImVec2(c.x, c.y - r * 0.62f), ImVec2(c.x + r * 0.22f, c.y - r * 0.34f),
                                  ImVec2(c.x, c.y - r * 0.08f), ImVec2(c.x - r * 0.22f, c.y - r * 0.34f), hi);
                return;
            }
        }

        switch (cat)
        {
        case ChecklistCat::Gear:
            dl->AddCircle(c, r * 0.52f, col, 20, 1.5f);
            dl->AddLine(ImVec2(c.x - r * 0.55f, c.y + r * 0.55f), ImVec2(c.x + r * 0.58f, c.y - r * 0.58f), hi, 2.6f);
            dl->AddLine(ImVec2(c.x - r * 0.50f, c.y + r * 0.08f), ImVec2(c.x - r * 0.08f, c.y + r * 0.50f), col, 2.4f);
            dl->AddCircleFilled(ImVec2(c.x - r * 0.58f, c.y + r * 0.58f), r * 0.11f, hi);
            break;
        case ChecklistCat::Lore:
            dl->AddRectFilled(ImVec2(c.x - r * 0.44f, c.y - r * 0.56f), ImVec2(c.x + r * 0.44f, c.y + r * 0.56f), IM_COL32(34, 28, 22, 240), 2.0f);
            dl->AddRect(ImVec2(c.x - r * 0.44f, c.y - r * 0.56f), ImVec2(c.x + r * 0.44f, c.y + r * 0.56f), col, 2.0f, 0, 1.8f);
            dl->AddLine(ImVec2(c.x - r * 0.24f, c.y - r * 0.28f), ImVec2(c.x + r * 0.24f, c.y - r * 0.28f), hi, 1.4f);
            dl->AddLine(ImVec2(c.x - r * 0.24f, c.y - r * 0.04f), ImVec2(c.x + r * 0.24f, c.y - r * 0.04f), col, 1.4f);
            dl->AddCircleFilled(ImVec2(c.x + r * 0.16f, c.y + r * 0.28f), r * 0.16f, IM_COL32(180, 40, 44, 240));
            break;
        case ChecklistCat::MountsPets:
            dl->PathClear();
            dl->PathArcTo(c, r * 0.48f, -0.55f, 3.69f, 20);
            dl->PathStroke(col, ImDrawFlags_None, 3.0f);
            dl->AddCircleFilled(ImVec2(c.x - r * 0.36f, c.y + r * 0.34f), r * 0.11f, hi);
            dl->AddCircleFilled(ImVec2(c.x + r * 0.36f, c.y + r * 0.34f), r * 0.11f, hi);
            dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.48f), r * 0.11f, hi);
            break;
        case ChecklistCat::Housing:
            dl->AddTriangleFilled(ImVec2(c.x, c.y - r * 0.58f), ImVec2(c.x + r * 0.60f, c.y - r * 0.02f),
                                  ImVec2(c.x - r * 0.60f, c.y - r * 0.02f), col);
            dl->AddRect(ImVec2(c.x - r * 0.42f, c.y - r * 0.02f), ImVec2(c.x + r * 0.42f, c.y + r * 0.54f), hi, 0.0f, 0, 1.8f);
            dl->AddRectFilled(ImVec2(c.x - r * 0.14f, c.y + r * 0.18f), ImVec2(c.x + r * 0.14f, c.y + r * 0.54f), col);
            break;
        case ChecklistCat::Cooking:
            dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.18f), r * 0.44f, col, 20);
            dl->AddCircle(ImVec2(c.x, c.y + r * 0.18f), r * 0.44f, hi, 20, 1.4f);
            dl->AddRectFilled(ImVec2(c.x - r * 0.14f, c.y - r * 0.54f), ImVec2(c.x + r * 0.14f, c.y - r * 0.22f), hi);
            dl->AddRectFilled(ImVec2(c.x - r * 0.24f, c.y - r * 0.58f), ImVec2(c.x + r * 0.24f, c.y - r * 0.46f), col);
            break;
        case ChecklistCat::Abyss:
            dl->AddQuadFilled(ImVec2(c.x, c.y - r * 0.68f), ImVec2(c.x + r * 0.18f, c.y),
                              ImVec2(c.x, c.y + r * 0.68f), ImVec2(c.x - r * 0.18f, c.y), col);
            dl->AddQuadFilled(ImVec2(c.x - r * 0.68f, c.y), ImVec2(c.x, c.y - r * 0.18f),
                              ImVec2(c.x + r * 0.68f, c.y), ImVec2(c.x, c.y + r * 0.18f), hi);
            dl->AddCircle(c, r * 0.36f, col, 20, 1.4f);
            break;
        case ChecklistCat::Ships:
            dl->AddTriangleFilled(ImVec2(c.x - r * 0.06f, c.y - r * 0.62f), ImVec2(c.x + r * 0.48f, c.y + r * 0.16f),
                                  ImVec2(c.x - r * 0.34f, c.y + r * 0.16f), col);
            dl->AddQuadFilled(ImVec2(c.x - r * 0.56f, c.y + r * 0.24f), ImVec2(c.x + r * 0.56f, c.y + r * 0.24f),
                              ImVec2(c.x + r * 0.36f, c.y + r * 0.54f), ImVec2(c.x - r * 0.36f, c.y + r * 0.54f), hi);
            break;
        case ChecklistCat::Keys:
            dl->AddCircle(ImVec2(c.x - r * 0.28f, c.y - r * 0.22f), r * 0.26f, hi, 18, 2.2f);
            dl->AddLine(ImVec2(c.x - r * 0.10f, c.y - r * 0.04f), ImVec2(c.x + r * 0.54f, c.y + r * 0.54f), col, 2.6f);
            dl->AddLine(ImVec2(c.x + r * 0.32f, c.y + r * 0.32f), ImVec2(c.x + r * 0.14f, c.y + r * 0.50f), hi, 2.2f);
            dl->AddLine(ImVec2(c.x + r * 0.48f, c.y + r * 0.48f), ImVec2(c.x + r * 0.30f, c.y + r * 0.64f), hi, 2.2f);
            break;
        case ChecklistCat::AbyssGear:
            dl->AddCircleFilled(c, r * 0.48f, IM_COL32(30, 38, 65, 220), 24);
            dl->AddCircleFilled(c, r * 0.28f, col, 20);
            dl->AddCircle(c, r * 0.52f, hi, 24, 1.8f);
            dl->AddCircle(c, r * 0.36f, IM_COL32(110, 195, 255, 210), 20, 1.3f);
            break;
        case ChecklistCat::Materials:
        default:
            dl->AddCircleFilled(c, r * 0.52f, IM_COL32(46, 38, 24, 210), 24);
            dl->AddCircle(c, r * 0.52f, col, 24, 1.8f);
            dl->AddCircle(c, r * 0.26f, hi, 18, 1.4f);
            dl->AddCircleFilled(c, r * 0.10f, hi);
            break;
        }
    }

    static const char* CardinalDir(float dx, float dz)
    {
        const float deg = std::atan2(dx, dz) * 57.2957795f;
        const float a = deg < 0.0f ? deg + 360.0f : deg;
        static const char* kDirs[] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
        return kDirs[static_cast<int>((a + 22.5f) / 45.0f) & 7];
    }

    // Unified CrimsonQoL UI state
    enum class CcNavMode { Overview = 0, MyCollection, Category, History, Wishlist, BagStorage, Bestiary, MapView, SettingsView, CraftProfit, Bonds };
    static CcNavMode   s_ccNav = CcNavMode::Overview;
    static int         s_ccCat = 0;        // 0..9
    static int         s_ccSub = -1;       // -1 = all in category, -2 = Gear Sets view
    static int         s_ccPetFilter = 0;  // 0 = All, 1 = Dogs, 2 = Cats, 3 = Birds, 4 = Others
    static std::string s_ccSelSetKey;      // non-empty when inspecting a complete Armor Set
    struct CcSetBackState
    {
        bool valid = false;
        CcNavMode nav = CcNavMode::Overview;
        int cat = 0, sub = -1, onlyMissing = 0, onlyNearby = 0, sortMode = 0, originFilter = 0, tierFilter = 0;
        uint32_t itemKey = 0;
        float centerScrollY = 0.0f;
        char query[96] = {};
        std::string setKey;
    };
    static CcSetBackState s_ccSetBack;
    static bool        s_ccScrollToSet = false;
    static int         s_originFilter = 0;
    static float       s_ccOverviewScrollY = 0.0f;
    static float       s_ccItemsScrollY = 0.0f;
    static float       s_ccRestoreScrollY = 0.0f;
    static bool        s_ccRestoreCenterScroll = false;
    static uint32_t     s_ccSetFocusItemKey = 0;
    static int         s_ccCfgTab = 0;     // 0=General..11=Notices
    static int         s_gamepadTabDelta = 0; // -1 = LB, +1 = RB
    static uint32_t    s_ccSelKey = 0;     // Item key OR synthetic Mount (0x81...) / Pet (0x82...) key
    static std::string s_bestJumpEnemy;    // one-shot enemy focus requested from an item source
    static bool        s_ccDetailScroll = false;
    static bool        s_ccInitStyle = false;
    static int         s_tierFilter = 0;   // 0=All, -1=T3+, 5=T5, 4=T4, 3=T3, 2=T2, 1=T1
    static bool        s_expandSubRecipes = false;

    struct WishlistGoal
    {
        uint32_t key = 0;
        int      qty = 1;
    };
    static std::vector<WishlistGoal> s_wishlistGoals;
    static bool                      s_wishlistLoaded = false;
    static bool                      s_goalsHudVisible = true;
    static uint64_t                  s_wishlistVersion = 1;

    static std::wstring GoalsPath()
    {
        return Paths::ProfileFile(L"CrimsonQoL.goals.tsv");
    }

    static bool SaveWishlist()
    {
        ++s_wishlistVersion;
        Paths::EnsureProfileDir();
        const std::wstring path = GoalsPath();
        if (path.empty()) return false;
        FILE* fp = nullptr;
        if (_wfopen_s(&fp, path.c_str(), L"wb") != 0 || !fp) return false;
        fprintf(fp, "#hud=%d\n", s_goalsHudVisible ? 1 : 0);
        for (const WishlistGoal& g : s_wishlistGoals)
        {
            if (g.key) fprintf(fp, "%u\t%d\n", g.key, std::clamp(g.qty, 1, 999));
        }
        fclose(fp);
        return true;
    }

    static void EnsureWishlistLoaded()
    {
        if (s_wishlistLoaded) return;
        s_wishlistLoaded = true;
        ++s_wishlistVersion;
        const std::wstring path = GoalsPath();
        if (path.empty()) return;
        FILE* fp = nullptr;
        if (_wfopen_s(&fp, path.c_str(), L"rb") != 0 || !fp) return;
        char line[128];
        while (fgets(line, sizeof line, fp))
        {
            if (strncmp(line, "#hud=", 5) == 0)
            {
                s_goalsHudVisible = (std::atoi(line + 5) != 0);
                continue;
            }
            if (line[0] == '#' || line[0] == '\r' || line[0] == '\n') continue;
            uint32_t k = 0;
            int q = 1;
            const int parsed = sscanf_s(line, "%u\t%d", &k, &q);
            if (parsed >= 1 && k)
            {
                q = (parsed >= 2) ? std::clamp(q, 1, 999) : 1;
                bool dup = false;
                for (auto& g : s_wishlistGoals)
                {
                    if (g.key == k) { g.qty = q; dup = true; break; }
                }
                if (!dup) s_wishlistGoals.push_back({ k, q });
            }
        }
        fclose(fp);
    }

    static bool IsWishlisted(uint32_t key)
    {
        EnsureWishlistLoaded();
        if (!key) return false;
        for (const WishlistGoal& g : s_wishlistGoals)
            if (g.key == key) return true;
        return false;
    }

    static void ToggleWishlist(uint32_t key)
    {
        EnsureWishlistLoaded();
        if (!key) return;
        for (auto it = s_wishlistGoals.begin(); it != s_wishlistGoals.end(); ++it)
        {
            if (it->key == key) { s_wishlistGoals.erase(it); SaveWishlist(); return; }
        }
        s_wishlistGoals.push_back({ key, 1 });
        SaveWishlist();
    }

    static bool AddWishlistGoal(uint32_t key, int qty = 1)
    {
        EnsureWishlistLoaded();
        if (!key) return false;
        for (const WishlistGoal& g : s_wishlistGoals)
            if (g.key == key) return false;
        s_wishlistGoals.push_back({ key, std::clamp(qty, 1, 999) });
        SaveWishlist();
        return true;
    }

    static void SetWishlistQty(uint32_t key, int qty)
    {
        EnsureWishlistLoaded();
        for (WishlistGoal& g : s_wishlistGoals)
        {
            if (g.key == key)
            {
                g.qty = std::clamp(qty, 1, 999);
                SaveWishlist();
                return;
            }
        }
    }

    static void ClearWishlist()
    {
        EnsureWishlistLoaded();
        s_wishlistGoals.clear();
        SaveWishlist();
    }

    static uint32_t s_compareKey = 0;

    struct RouteStop
    {
        uint32_t    key = 0;
        float       x = 0.0f, y = 0.0f, z = 0.0f;
        std::string name;
    };
    static std::vector<RouteStop> s_routeStops;
    static size_t                 s_routeIdx    = 0;
    static bool                   s_routeActive = false;
    static std::string            s_routeTitle;

    static void SyncGoalNeedsToChecklist(const std::vector<Checklist::GoalNeedEntry>& needs)
    {
        Checklist::SetGoalNeeds(needs, Checklist::GoalNeedSource::Goals);
    }

    static void StopChainRoute()
    {
        s_routeActive = false;
        s_routeStops.clear();
        s_routeIdx = 0;
        s_routeTitle.clear();
    }

    static void NavigateToRouteStop(size_t idx)
    {
        if (idx >= s_routeStops.size())
        {
            s_routeActive = false;
            State::Get().Notify(TR("Collection route completed!"), 2800);
            return;
        }
        s_routeIdx = idx;
        const RouteStop& rs = s_routeStops[idx];
        const Item* it = ItemDb::Find(rs.key);
        const char* klassNote = it ? it->klass.c_str() : "";
        const uint32_t pid = MapPins::AddPin(rs.x, rs.y, rs.z, PinKind::Collectible, rs.key, rs.name.c_str(), klassNote, 4.0f);
        if (pid) MapPins::FollowPin(pid);
        if (rs.key) Checklist::SetTrackedKey(rs.key);
        events::SetWorldMapPin(rs.x, rs.y, rs.z, 0);
        char msg[160];
        snprintf(msg, sizeof msg, TR("Route stop %zu/%zu: %s"), idx + 1, s_routeStops.size(), rs.name.c_str());
        State::Get().Notify(msg, 2600);
    }

    static void StartChainRoute(const char* title, std::vector<RouteStop> candidates, float startX, float startZ, bool hasPos)
    {
        StopChainRoute();
        if (candidates.empty())
        {
            State::Get().Notify(TR("No uncollected stops with coordinates found for route."), 2600);
            return;
        }
        // Greedy Nearest-Neighbor ordering once on click (never per frame)
        s_routeStops.reserve(std::min<size_t>(candidates.size(), 96));
        float cx = hasPos ? startX : candidates[0].x;
        float cz = hasPos ? startZ : candidates[0].z;
        std::vector<uint8_t> used(candidates.size(), 0);
        const size_t limit = std::min<size_t>(candidates.size(), 96);
        for (size_t step = 0; step < limit; ++step)
        {
            size_t bestI = SIZE_MAX;
            float bestD2 = FLT_MAX;
            for (size_t i = 0; i < candidates.size(); ++i)
            {
                if (used[i]) continue;
                const float dx = candidates[i].x - cx;
                const float dz = candidates[i].z - cz;
                const float d2 = dx * dx + dz * dz;
                if (d2 < bestD2) { bestD2 = d2; bestI = i; }
            }
            if (bestI == SIZE_MAX) break;
            used[bestI] = 1;
            cx = candidates[bestI].x;
            cz = candidates[bestI].z;
            s_routeStops.push_back(std::move(candidates[bestI]));
        }
        s_routeTitle = title ? title : "";
        s_routeActive = !s_routeStops.empty();
        if (s_routeActive) NavigateToRouteStop(0);
    }

    static void UpdateActiveRoute()
    {
        if (!s_routeActive || s_routeIdx >= s_routeStops.size()) return;
        static ULONGLONG s_lastChk = 0;
        const ULONGLONG now = GetTickCount64();
        if ((now - s_lastChk) < 400) return;
        s_lastChk = now;

        const RouteStop& cur = s_routeStops[s_routeIdx];
        bool advance = (cur.key && Checklist::IsOwned(cur.key));
        if (!advance)
        {
            const loot::Status ls = loot::GetStatus();
            if (ls.hasPos)
            {
                const float dx = cur.x - ls.playerX;
                const float dz = cur.z - ls.playerZ;
                if (dx * dx + dz * dz <= 144.0f) // <= 12 m arrival
                    advance = true;
            }
        }
        if (advance)
            NavigateToRouteStop(s_routeIdx + 1);
    }

    static const char* ItemDisplayName(const Item* it);

    static ActiveNavigationTarget GetActiveNavigationTarget(const RadarOptions& opt,
                                                              const loot::Status* ls,
                                                              bool autoClearOwnedPin)
    {
        ActiveNavigationTarget out;
        if (CraftRoute::Active())
        {
            const CraftRoute::Status crs = CraftRoute::GetStatus();
            if (crs.active && crs.hasTarget)
            {
                out.active = true;
                out.kind = NavTargetKind::CraftRoute;
                out.itemKey = crs.targetKey;
                out.hasCoords = true;
                out.x = crs.tx; out.y = crs.ty; out.z = crs.tz;
                out.isStation = (crs.phase == CraftRoute::Phase::Crafting);
                out.label = crs.targetLabel.empty() ? TR("Auto-GPS") : crs.targetLabel;
                return out;
            }
        }
        if (s_routeActive && s_routeIdx < s_routeStops.size())
        {
            const RouteStop& rs = s_routeStops[s_routeIdx];
            out.active = true;
            out.kind = NavTargetKind::ChainRoute;
            out.pinId = opt.followedPin;
            out.itemKey = rs.key;
            out.hasCoords = true;
            out.x = rs.x; out.y = rs.y; out.z = rs.z;
            out.routeIndex = s_routeIdx + 1;
            out.routeTotal = s_routeStops.size();
            out.label = rs.name;
            return out;
        }
        if (opt.followedPin)
        {
            MapPin fp{};
            if (MapPins::FindPin(opt.followedPin, &fp))
            {
                // A collected target is no longer a useful destination. Remove its
                // active pin and the game's waypoint as soon as the checklist updates.
                if (autoClearOwnedPin && fp.itemKey && Checklist::IsOwned(fp.itemKey))
                {
                    MapPins::RemovePin(fp.id);
                    if (Checklist::TrackedKey() == fp.itemKey) Checklist::SetTrackedKey(0);
                    events::ClearWorldMapDestination();
                }
                else
                {
                    out.active = true;
                    out.kind = NavTargetKind::FollowedPin;
                    out.pinId = fp.id;
                    out.itemKey = fp.itemKey;
                    out.hasCoords = true;
                    out.x = fp.x; out.y = fp.y; out.z = fp.z;
                    out.label = fp.name[0] ? fp.name : TR(MapPins::KindName(fp.kind));
                    return out;
                }
            }
        }
        if (const uint32_t tk = Checklist::TrackedKey())
        {
            if (const Item* ti = ItemDb::Find(tk))
            {
                out.active = true;
                out.kind = NavTargetKind::TrackedItem;
                out.itemKey = tk;
                out.label = ItemDisplayName(ti);
                if (ls && ls->started && ls->actorManager)
                {
                    static loot::Nearby s_trkNear[loot::kNearbyRows];
                    const int nn = loot::CopyNearby(s_trkNear, loot::kNearbyRows);
                    for (int i = 0; i < nn; ++i)
                    {
                        if (s_trkNear[i].itemKey == tk)
                        {
                            out.hasCoords = true;
                            out.x = s_trkNear[i].x; out.y = s_trkNear[i].y; out.z = s_trkNear[i].z;
                            break;
                        }
                    }
                }
                if (!out.hasCoords)
                {
                    Checklist::ItemCoord tc{};
                    if (Checklist::CoordsOf(tk, &tc))
                    {
                        out.hasCoords = true;
                        out.x = tc.x; out.y = tc.y; out.z = tc.z;
                    }
                }
                return out;
            }
        }
        return out;
    }

    struct SavedCircuit
    {
        std::string            name;
        std::vector<RouteStop> stops;
    };
    static std::vector<SavedCircuit> s_savedCircuits;
    static bool                      s_circuitsLoaded = false;

    static std::wstring RoutesPath()
    {
        return Paths::ProfileFile(L"CrimsonQoL.routes.tsv");
    }

    static bool SaveCircuitsFile()
    {
        Paths::EnsureProfileDir();
        const std::wstring path = RoutesPath();
        if (path.empty()) return false;
        FILE* fp = nullptr;
        if (_wfopen_s(&fp, path.c_str(), L"wb") != 0 || !fp) return false;
        for (const SavedCircuit& sc : s_savedCircuits)
        {
            if (sc.name.empty() || sc.stops.empty()) continue;
            fprintf(fp, "ROUTE\t%s\n", sc.name.c_str());
            for (const RouteStop& st : sc.stops)
            {
                std::string cleanName = st.name;
                for (char& ch : cleanName) if (ch == '\t' || ch == '\r' || ch == '\n') ch = ' ';
                fprintf(fp, "STOP\t%u\t%.2f\t%.2f\t%.2f\t%s\n", st.key, st.x, st.y, st.z, cleanName.c_str());
            }
        }
        fclose(fp);
        return true;
    }

    static void EnsureSavedCircuitsLoaded()
    {
        if (s_circuitsLoaded) return;
        s_circuitsLoaded = true;
        s_savedCircuits.clear();
        const std::wstring path = RoutesPath();
        if (path.empty()) return;
        FILE* fp = nullptr;
        if (_wfopen_s(&fp, path.c_str(), L"rb") != 0 || !fp) return;
        char line[512];
        while (fgets(line, sizeof line, fp))
        {
            size_t len = strlen(line);
            while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = 0;
            if (!len || line[0] == '#') continue;
            if (strncmp(line, "ROUTE\t", 6) == 0 && line[6])
            {
                s_savedCircuits.push_back({ line + 6, {} });
            }
            else if (strncmp(line, "STOP\t", 5) == 0 && !s_savedCircuits.empty())
            {
                uint32_t k = 0;
                float sx = 0.0f, sy = 0.0f, sz = 0.0f;
                char nm[256] = "";
                if (sscanf_s(line + 5, "%u\t%f\t%f\t%f\t%255[^\t\n]", &k, &sx, &sy, &sz, nm, static_cast<unsigned>(sizeof nm)) >= 4)
                {
                    s_savedCircuits.back().stops.push_back({ k, sx, sy, sz, nm[0] ? nm : "Stop" });
                }
            }
        }
        fclose(fp);
    }

    static bool SaveCollectionNow()
    {
        const bool checklistSaved = Checklist::Save(true);
        const bool pinsSaved = MapPins::Save(true);
        const bool chestsSaved = OpenedChests::Save(true);
        const bool bondsSaved = Bonds::Save(true);
        EnsureWishlistLoaded();
        const bool goalsSaved = SaveWishlist();
        EnsureSavedCircuitsLoaded();
        const bool routesSaved = SaveCircuitsFile();
        return checklistSaved && pinsSaved && chestsSaved && bondsSaved && goalsSaved && routesSaved;
    }

    static void ReloadCollectionState(bool stampEmptyChecklist)
    {
        CraftRoute::Stop();
        const bool allowLegacy = !stampEmptyChecklist &&
                                 Paths::IsDefaultProfileName(Paths::ActiveProfile().c_str());
        Checklist::Load(allowLegacy);
        if (stampEmptyChecklist)
            Checklist::Save(true);
        MapPins::Load();
        OpenedChests::Load();
        Bonds::Load();
        ResetBondsTabState();
        s_wishlistGoals.clear();
        s_wishlistLoaded = false;
        s_goalsHudVisible = true;
        EnsureWishlistLoaded();
        s_savedCircuits.clear();
        s_circuitsLoaded = false;
        EnsureSavedCircuitsLoaded();
        StopChainRoute();
        s_ccSelKey = 0;
        s_ccSelSetKey.clear();
    }

    // --- Operating Mode & Playthrough Profile Coordinators + UI -------------
    static bool  s_showCapDowngradeNotice   = false;
    static bool  s_suggestPauseOnSaveChange = false;
    static bool  s_openTopModePopupNext     = false;
    static char  s_profFeedback[192]        = "";
    static DWORD s_profFeedbackUntil        = 0;
    static bool  s_profFeedbackErr          = false;

    static void SetProfileFeedback(const char* msg, bool isErr = false)
    {
        snprintf(s_profFeedback, sizeof s_profFeedback, "%s", msg ? msg : "");
        s_profFeedbackUntil = GetTickCount() + 5000;
        s_profFeedbackErr   = isErr;
    }

    static std::string ProfileDisplayName(const std::string& rawName)
    {
        return (rawName.empty() || rawName == "Default") ? std::string(TR("Default")) : rawName;
    }

    static void ApplyOperatingModeUI(Config& c, AppMode targetMode)
    {
        if (targetMode == AppMode::Custom) return;
        const bool hadExpandedCaps = (c.bagMaxSlots > 0 || c.storageMaxSlots > 0);
        c.firstRunModeBannerDismissed = true;
        Settings::ApplyModeToConfig(c, targetMode);
        Settings::MarkDirty();
        Settings::Save();
        const bool nowZeroCaps = (c.bagMaxSlots <= 0 && c.storageMaxSlots <= 0);
        if (hadExpandedCaps && nowZeroCaps)
            s_showCapDowngradeNotice = true;
        else if (!nowZeroCaps)
            s_showCapDowngradeNotice = false;

        if (targetMode == AppMode::TrackerOnly)
            State::Get().Notify(TR("CrimsonQoL: switched to Tracker-Only mode"));
        else if (targetMode == AppMode::TrackerAndLoot)
            State::Get().Notify(TR("CrimsonQoL: switched to Tracker + Auto-Loot mode"));
        else if (targetMode == AppMode::Full)
            State::Get().Notify(TR("CrimsonQoL: switched to Full mode (Loot + 1460 Slots)"));
    }

    static bool SwitchProfile(Config& c, const char* targetName)
    {
        std::string clean = Paths::CleanProfileName(targetName);
        if (clean.empty()) clean = "Default";
        const std::string current = Paths::ActiveProfile();
        if (_stricmp(clean.c_str(), current.c_str()) == 0)
        {
            loot::ClearSaveChangeAutoPause();
            loot::SetTrackingPaused(c.pauseTracking);
            return true;
        }

        // 1. Flush active profile stores before switching ProfileDir
        Checklist::Save(false);
        MapPins::Save(false);
        OpenedChests::Save(false);
        Bonds::Save(false);
        if (s_wishlistLoaded) SaveWishlist();
        if (s_circuitsLoaded) SaveCircuitsFile();

        // 2. Pause tracking during transition
        loot::SetTrackingPaused(true);

        // 3. Switch active profile path & persist ActiveProfile= in CrimsonQoL.ini
        const std::string applied = Paths::SetActiveProfile(clean.c_str());
        c.activeProfile = (applied == "Default") ? std::string() : applied;
        Settings::MarkDirty();
        Settings::Save();

        // 4. Reload all 5 per-playthrough stores & clear active routes/selections
        ReloadCollectionState(false);

        // 5. Bump engine sync epoch so mounts, pets, knowledge & equipped gear re-sync
        loot::ResetTrackingSyncCaches();

        // 6. Restore pause state (unpause unless user explicitly paused)
        loot::ClearSaveChangeAutoPause();
        loot::SetTrackingPaused(c.pauseTracking);

        char msg[192];
        snprintf(msg, sizeof msg, TR("Switched to profile: %s"), ProfileDisplayName(applied).c_str());
        SetProfileFeedback(msg, false);
        State::Get().Notify(msg);
        LOG("[profile] switched active playthrough profile: %s -> %s", current.c_str(), applied.c_str());
        return true;
    }

    static void ResetActiveProfileProgress(Config& c)
    {
        loot::SetTrackingPaused(true);
        const std::wstring dir = Paths::ProfileDir();
        static const wchar_t* const kFiles[] = {
            L"CrimsonQoL.checklist.tsv",
            L"CrimsonQoL.pins.tsv",
            L"CrimsonQoL.opened_chests.tsv",
            L"CrimsonQoL.goals.tsv",
            L"CrimsonQoL.routes.tsv",
            L"CrimsonQoL.bonds.tsv",
        };
        for (const wchar_t* fn : kFiles)
            DeleteFileW((dir + fn).c_str());

        ReloadCollectionState(true);
        loot::ResetTrackingSyncCaches();
        loot::ClearSaveChangeAutoPause();
        loot::SetTrackingPaused(c.pauseTracking);

        char msg[192];
        snprintf(msg, sizeof msg, TR("Profile progress cleared: %s"), ProfileDisplayName(Paths::ActiveProfile()).c_str());
        SetProfileFeedback(msg, false);
        LOG("[profile] cleared progress in active profile: %s", Paths::ActiveProfile().c_str());
    }

    static void SetUserTrackingPaused(Config& c, bool pause)
    {
        c.pauseTracking = pause;
        Settings::MarkDirty();
        Settings::Save();
        if (!pause)
        {
            loot::ClearSaveChangeAutoPause();
            loot::SetTrackingPaused(false);
            loot::ResetTrackingSyncCaches();
        }
        else
        {
            loot::SetTrackingPaused(true);
        }
    }

    static float CalcModeChoiceCardHeight(const char* desc, float cardW)
    {
        const float padX = 12.0f * g_scale;
        const float padY = 8.0f * g_scale;
        ImFont* titleFont = g_fontSub ? g_fontSub : ImGui::GetFont();
        ImFont* bodyFont  = g_fontSmall ? g_fontSmall : ImGui::GetFont();
        const float titleRowH = std::max(titleFont->FontSize, bodyFont->FontSize + 5.0f * g_scale);
        const float titleGap  = 4.0f * g_scale;
        const float wrapW     = std::max(40.0f * g_scale, cardW - padX * 2.0f);
        float descH = 0.0f;
        if (desc && desc[0])
        {
            ImGui::PushFont(bodyFont);
            const float calcH = ImGui::CalcTextSize(desc, nullptr, false, wrapW).y;
            ImGui::PopFont();
            const float fontH = bodyFont->CalcTextSizeA(bodyFont->FontSize, FLT_MAX, wrapW, desc).y;
            descH = std::max(calcH, fontH);
        }
        const float safety = 6.0f * g_scale;
        return std::ceil(padY + titleRowH + titleGap + descH + padY + safety);
    }

    static void DrawModeChoiceCard(const char* id, const char* title, const char* desc,
                                   bool active, ImU32 accentCol, float cardW, float cardH,
                                   bool& outClicked)
    {
        outClicked = ImGui::InvisibleButton(id, ImVec2(cardW, cardH));
        const bool hov = ImGui::IsItemHovered();
        const ImVec2 p0 = ImGui::GetItemRectMin();
        const ImVec2 p1 = ImGui::GetItemRectMax();
        ImDrawList* dl = ImGui::GetWindowDrawList();

        const ImU32 bgCol = active
            ? IM_COL32(28, 25, 20, 242)
            : (hov ? IM_COL32(24, 27, 34, 236) : IM_COL32(15, 17, 22, 228));
        const ImU32 rimCol = active
            ? accentCol
            : (hov ? IM_COL32(200, 173, 124, 150) : IM_COL32(196, 173, 132, 72));
        dl->AddRectFilled(p0, p1, bgCol, 4.0f * g_scale);
        dl->AddRectFilled(p0, ImVec2(p0.x + 3.0f * g_scale, p1.y),
                          active ? accentCol : IM_COL32(120, 108, 86, 110), 2.0f * g_scale);
        dl->AddRect(p0, p1, rimCol, 4.0f * g_scale, 0, (active ? 1.5f : 1.0f) * g_scale);

        const float padX = 12.0f * g_scale;
        const float padY = 8.0f * g_scale;
        ImFont* titleFont = g_fontSub ? g_fontSub : ImGui::GetFont();
        const float titleSz = titleFont->FontSize;
        ImFont* smFont = g_fontSmall ? g_fontSmall : ImGui::GetFont();
        const float smSz = smFont->FontSize;
        const ImU32 titleCol = active
            ? ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kGoldChamp)
            : ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kIvoryText);

        float titleMaxW = std::max(40.0f * g_scale, cardW - padX * 2.0f);
        if (active)
        {
            const char* badge = TR("ACTIVE");
            const ImVec2 bsz = smFont->CalcTextSizeA(smSz, FLT_MAX, 0.0f, badge);
            const ImVec2 bp0(p1.x - bsz.x - 16.0f * g_scale, p0.y + padY + 1.0f * g_scale);
            const ImVec2 bp1(p1.x - 8.0f * g_scale, bp0.y + bsz.y + 4.0f * g_scale);
            dl->AddRectFilled(bp0, bp1, (accentCol & 0x00FFFFFFu) | (52u << 24), 3.0f * g_scale);
            dl->AddRect(bp0, bp1, (accentCol & 0x00FFFFFFu) | (190u << 24), 3.0f * g_scale, 0, 1.0f * g_scale);
            dl->AddText(smFont, smSz, ImVec2(bp0.x + 4.0f * g_scale, bp0.y + 2.0f * g_scale), accentCol, badge);
            titleMaxW = std::max(40.0f * g_scale, bp0.x - 6.0f * g_scale - (p0.x + padX));
        }

        char titleBuf[160];
        const char* dispTitle = FitCardLabelBuf(titleFont, titleSz, title, titleMaxW, titleBuf, sizeof titleBuf);
        dl->AddText(titleFont, titleSz, ImVec2(p0.x + padX, p0.y + padY), titleCol, dispTitle);

        ImFont* bodyFont = smFont;
        const float bodySz = smSz;
        const float titleRowH = std::max(titleSz, bodySz + 5.0f * g_scale);
        const float descY = p0.y + padY + titleRowH + 4.0f * g_scale;
        const float wrapW = std::max(40.0f * g_scale, cardW - padX * 2.0f);
        dl->PushClipRect(ImVec2(p0.x + padX, descY), ImVec2(p1.x - padX, p1.y - 4.0f * g_scale), true);
        dl->AddText(bodyFont, bodySz, ImVec2(p0.x + padX, descY),
                    ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kMutedText),
                    desc, nullptr, wrapW);
        dl->PopClipRect();
    }

    static void DrawOperatingModeSection(Config& c)
    {
        ml::ui::Widgets::SectionCardBegin("gen_op_mode", TR("Operating Mode"),
                                          TR("Choose how CrimsonQoL interacts with the game: tracker only, auto-loot, or full convenience."),
                                          g_fontSub, g_scale);
        const AppMode curMode = Settings::DetectMode(c);
        const float availW = std::max(220.0f * g_scale, ImGui::GetContentRegionAvail().x);
        const float gap = 10.0f * g_scale;
        const bool threeCol = availW >= 660.0f * g_scale;
        const float cardW = threeCol ? std::floor((availW - 2.0f * gap) / 3.0f) : availW;

        const char* desc0 = TR("Collection, World Map, Radar and Pins only. Auto-loot, F10/F11 hotkeys and slot expansion off.");
        const char* desc1 = TR("Enables automatic looting and gathering (F10/F11) while keeping vanilla bag and storage slot limits.");
        const char* desc2 = TR("Full automatic looting plus safe native 1460-slot capacity for backpack and storage chests.");
        const float h0 = CalcModeChoiceCardHeight(desc0, cardW);
        const float h1 = CalcModeChoiceCardHeight(desc1, cardW);
        const float h2 = CalcModeChoiceCardHeight(desc2, cardW);
        const float cardH = std::max(h0, std::max(h1, h2));

        const ImU32 colNeutral = IM_COL32(196, 178, 142, 235);
        const ImU32 colLoot    = ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kSageText);
        const ImU32 colFull    = ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kGoldChamp);

        bool pick0 = false, pick1 = false, pick2 = false;
        DrawModeChoiceCard("##cfg_mode_tracker", TR("Tracker-Only"), desc0,
                           curMode == AppMode::TrackerOnly, colNeutral, cardW, cardH, pick0);
        if (threeCol) ImGui::SameLine(0.0f, gap);
        else ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));

        DrawModeChoiceCard("##cfg_mode_loot", TR("Tracker + Auto-Loot"), desc1,
                           curMode == AppMode::TrackerAndLoot, colLoot, cardW, cardH, pick1);
        if (threeCol) ImGui::SameLine(0.0f, gap);
        else ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));

        DrawModeChoiceCard("##cfg_mode_full", TR("Full (Loot + 1460 Slots)"), desc2,
                           curMode == AppMode::Full, colFull, cardW, cardH, pick2);

        if (pick0) ApplyOperatingModeUI(c, AppMode::TrackerOnly);
        if (pick1) ApplyOperatingModeUI(c, AppMode::TrackerAndLoot);
        if (pick2) ApplyOperatingModeUI(c, AppMode::Full);

        if (Settings::DetectMode(c) == AppMode::Custom)
        {
            ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
            ImGui::TextColored(ml::ui::Tokens::kAmberWarn, "%s", TR("Current mode: Custom"));
            ImGui::SameLine(0.0f, 8.0f * g_scale);
            ImGui::TextDisabled("%s", TR("Individual switches or slot capacities were customized beyond the 3 presets."));
        }

        if (c.bagMaxSlots > 0 || c.storageMaxSlots > 0 || s_showCapDowngradeNotice)
        {
            ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
            ImGui::TextColored(ml::ui::Tokens::kAmberWarn, "%s",
                               TR("Vanilla capacity applies fully on next save reload; clear excess items first."));
        }
        ml::ui::Widgets::SectionCardEnd(g_scale);
    }

    static void DrawProfilesSection(Config& c)
    {
        ml::ui::Widgets::SectionCardBegin("gen_profiles", TR("Playthrough Profiles"),
                                          TR("Separate collection progress, pins, opened chests, goals and routes per playthrough."),
                                          g_fontSub, g_scale);

        const std::vector<std::string> profiles = Paths::ListProfiles();
        const std::string activeProf = Paths::ActiveProfile();
        const bool isDefault = Paths::IsDefaultProfileName(activeProf.c_str());
        const std::string activeDisp = ProfileDisplayName(activeProf);

        if (loot::IsTrackingPaused())
        {
            const ImVec2 bp0 = ImGui::GetCursorScreenPos();
            const float bw = std::max(180.0f * g_scale, ImGui::GetContentRegionAvail().x);
            const float bh = 34.0f * g_scale;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(bp0, ImVec2(bp0.x + bw, bp0.y + bh), IM_COL32(48, 34, 14, 210), 4.0f * g_scale);
            dl->AddRect(bp0, ImVec2(bp0.x + bw, bp0.y + bh), IM_COL32(212, 154, 74, 210), 4.0f * g_scale, 0, 1.0f * g_scale);
            ImGui::SetCursorScreenPos(ImVec2(bp0.x + 10.0f * g_scale, bp0.y + 7.0f * g_scale));
            ImGui::TextColored(ml::ui::Tokens::kAmberWarn, "%s",
                               loot::WasAutoPausedBySaveChange()
                                   ? TR("Tracking auto-paused on save change. Confirm or switch profile, then click Resume tracking.")
                                   : TR("Tracking is paused. Collection marks, auto-pins and opened chests will not record until resumed."));
            ImGui::SetCursorScreenPos(ImVec2(bp0.x, bp0.y + bh + 6.0f * g_scale));
        }

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(TR("Active profile"));
        ImGui::SameLine(0.0f, 10.0f * g_scale);
        ImGui::SetNextItemWidth(240.0f * g_scale);
        if (ImGui::BeginCombo("##cfg_profile_combo", activeDisp.c_str()))
        {
            for (const std::string& p : profiles)
            {
                const bool sel = (_stricmp(p.c_str(), activeProf.c_str()) == 0);
                const std::string lbl = ProfileDisplayName(p);
                if (ImGui::Selectable(lbl.c_str(), sel))
                    SwitchProfile(c, p.c_str());
                if (sel) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }

        static char s_profNameBuf[48] = "";
        ImGui::SameLine(0.0f, 12.0f * g_scale);
        ImGui::SetNextItemWidth(210.0f * g_scale);
        ImGui::InputTextWithHint("##cfg_prof_name", TR("New or target name"), s_profNameBuf, sizeof s_profNameBuf);

        ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
        const ImVec4 profBtnBorder = ml::ui::Tokens::kHairline;
        if (PrettyButton(TR("Create"), false, nullptr, 12.0f, 5.0f, 3.0f, &profBtnBorder))
        {
            const std::string clean = Paths::CleanProfileName(s_profNameBuf);
            if (clean.empty() || clean == "Default")
                SetProfileFeedback(TR("Enter a valid profile name (no slashes, '..' or reserved characters)."), true);
            else if (Paths::ProfileExists(clean.c_str()))
                SetProfileFeedback(TR("A profile with that name already exists."), true);
            else if (Paths::CreateProfile(clean.c_str()))
            {
                const bool wasSingle = (profiles.size() <= 1);
                s_profNameBuf[0] = '\0';
                SwitchProfile(c, clean.c_str());
                if (wasSingle && !c.pauseOnSaveChange)
                    s_suggestPauseOnSaveChange = true;
                char msg[192];
                snprintf(msg, sizeof msg, TR("Profile created: %s"), clean.c_str());
                SetProfileFeedback(msg, false);
            }
            else
                SetProfileFeedback(TR("Could not create profile."), true);
        }
        if (ImGui::BeginItemTooltip()) { ImGui::TextUnformatted(TR("Creates a clean playthrough profile and switches to it.")); ImGui::EndTooltip(); }

        ImGui::SameLine(0.0f, 8.0f * g_scale);
        ImGui::BeginDisabled(isDefault);
        if (PrettyButton(TR("Rename"), false, nullptr, 12.0f, 5.0f, 3.0f, &profBtnBorder))
        {
            const std::string clean = Paths::CleanProfileName(s_profNameBuf);
            if (clean.empty() || clean == "Default")
                SetProfileFeedback(TR("Enter a valid profile name (no slashes, '..' or reserved characters)."), true);
            else if (Paths::ProfileExists(clean.c_str()))
                SetProfileFeedback(TR("A profile with that name already exists."), true);
            else
            {
                Checklist::Save(false);
                MapPins::Save(false);
                OpenedChests::Save(false);
                Bonds::Save(false);
                if (s_wishlistLoaded) SaveWishlist();
                if (s_circuitsLoaded) SaveCircuitsFile();
                if (Paths::RenameProfile(activeProf.c_str(), clean.c_str()))
                {
                    c.activeProfile = clean;
                    Settings::MarkDirty();
                    Settings::Save();
                    s_profNameBuf[0] = '\0';
                    char msg[192];
                    snprintf(msg, sizeof msg, TR("Profile renamed to: %s"), clean.c_str());
                    SetProfileFeedback(msg, false);
                }
                else
                    SetProfileFeedback(TR("Could not rename profile."), true);
            }
        }
        ImGui::EndDisabled();
        if (ImGui::BeginItemTooltip())
        {
            ImGui::TextUnformatted(isDefault
                ? TR("Default profile cannot be renamed or deleted (use Reset progress to clear it).")
                : TR("Renames the active profile folder."));
            ImGui::EndTooltip();
        }

        ImGui::SameLine(0.0f, 8.0f * g_scale);
        if (PrettyButton(TR("Duplicate"), false, nullptr, 12.0f, 5.0f, 3.0f, &profBtnBorder))
        {
            const std::string clean = Paths::CleanProfileName(s_profNameBuf);
            if (clean.empty() || clean == "Default")
                SetProfileFeedback(TR("Enter a valid profile name (no slashes, '..' or reserved characters)."), true);
            else if (Paths::ProfileExists(clean.c_str()))
                SetProfileFeedback(TR("A profile with that name already exists."), true);
            else
            {
                Checklist::Save(false);
                MapPins::Save(false);
                OpenedChests::Save(false);
                Bonds::Save(false);
                if (s_wishlistLoaded) SaveWishlist();
                if (s_circuitsLoaded) SaveCircuitsFile();
                if (Paths::DuplicateProfile(activeProf.c_str(), clean.c_str()))
                {
                    const bool wasSingle = (profiles.size() <= 1);
                    s_profNameBuf[0] = '\0';
                    SwitchProfile(c, clean.c_str());
                    if (wasSingle && !c.pauseOnSaveChange)
                        s_suggestPauseOnSaveChange = true;
                    char msg[192];
                    snprintf(msg, sizeof msg, TR("Profile duplicated to: %s"), clean.c_str());
                    SetProfileFeedback(msg, false);
                }
                else
                    SetProfileFeedback(TR("Could not duplicate profile."), true);
            }
        }
        if (ImGui::BeginItemTooltip()) { ImGui::TextUnformatted(TR("Copies all 5 collection files from the active profile into a new profile.")); ImGui::EndTooltip(); }

        ImGui::SameLine(0.0f, 8.0f * g_scale);
        if (PrettyConfirmButton("prof.reset", TR("Reset progress"), TR("Clear all marks in this profile?"), true, 12.0f, 5.0f, 3.0f, true))
            ResetActiveProfileProgress(c);
        if (ImGui::BeginItemTooltip())
        {
            ImGui::TextUnformatted(TR("Clears checklist, pins, opened chests, goals and routes in the active profile. Pause tracking first if a save is loaded and you do not want live items re-synced."));
            ImGui::EndTooltip();
        }

        ImGui::SameLine(0.0f, 8.0f * g_scale);
        ImGui::BeginDisabled(isDefault);
        if (PrettyConfirmButton("prof.delete", TR("Delete"), TR("Delete profile?"), true, 12.0f, 5.0f, 3.0f, true))
        {
            const std::string doomed = activeProf;
            SwitchProfile(c, "Default");
            if (Paths::DeleteProfile(doomed.c_str()))
            {
                char msg[192];
                snprintf(msg, sizeof msg, TR("Profile deleted: %s"), doomed.c_str());
                SetProfileFeedback(msg, false);
            }
            else
                SetProfileFeedback(TR("Could not delete profile."), true);
        }
        ImGui::EndDisabled();
        if (ImGui::BeginItemTooltip())
        {
            ImGui::TextUnformatted(isDefault
                ? TR("Default profile cannot be renamed or deleted (use Reset progress to clear it).")
                : TR("Switches back to Default and permanently deletes this profile folder."));
            ImGui::EndTooltip();
        }

        if (s_profFeedback[0] && static_cast<LONG>(s_profFeedbackUntil - GetTickCount()) > 0)
        {
            ImGui::Dummy(ImVec2(0.0f, 2.0f * g_scale));
            ImGui::TextColored(s_profFeedbackErr ? ml::ui::Tokens::kDangerText : ml::ui::Tokens::kGoldChamp,
                               "%s", s_profFeedback);
        }

        if ((s_suggestPauseOnSaveChange || profiles.size() >= 2) && !c.pauseOnSaveChange)
        {
            ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
            ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s",
                               TR("Multi-save tip: enable 'Auto-pause tracking on save change' to avoid mixing progress across playthroughs."));
        }

        ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
        bool pauseUi = loot::IsTrackingPaused();
        if (ml::ui::Widgets::Toggle(TR("Pause tracking"), &pauseUi,
                                    TR("Freezes automatic checklist, chest and auto-pin recording while keeping looting and live bag counts active."),
                                    g_scale))
        {
            SetUserTrackingPaused(c, pauseUi);
        }

        if (ml::ui::Widgets::Toggle(TR("Auto-pause tracking on save change"), &c.pauseOnSaveChange,
                                    TR("Automatically pauses tracking when a save or character transition is detected until you confirm or switch profile."),
                                    g_scale))
        {
            if (c.pauseOnSaveChange) s_suggestPauseOnSaveChange = false;
            Settings::MarkDirty();
            Settings::Save();
        }

        ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
        ImGui::TextDisabled(TR("Active folder: %s"), Paths::ProfileDirUtf8().c_str());
        ImGui::SameLine(0.0f, 8.0f * g_scale);
        ImGui::PushID("open_prof_dir");
        if (ImGui::SmallButton(TR("Open folder")))
        {
            Paths::EnsureProfileDir();
            ShellExecuteW(nullptr, L"open", Paths::ProfileDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        ImGui::PopID();
        ImGui::TextDisabled("%s", TR("Local backups and portable exports (.cqol) target the currently active profile."));

        ml::ui::Widgets::SectionCardEnd(g_scale);
    }

    static void SaveOrReplaceCircuit(const char* name, const std::vector<RouteStop>& stops)
    {
        if (!name || !name[0] || stops.empty()) return;
        EnsureSavedCircuitsLoaded();
        std::string nm(name);
        for (char& ch : nm) if (ch == '\t' || ch == '\r' || ch == '\n') ch = ' ';
        for (SavedCircuit& sc : s_savedCircuits)
        {
            if (_stricmp(sc.name.c_str(), nm.c_str()) == 0)
            {
                sc.stops = stops;
                SaveCircuitsFile();
                return;
            }
        }
        s_savedCircuits.push_back({ nm, stops });
        SaveCircuitsFile();
    }

    static bool IsSynthMountKey(uint32_t key) { return (key & 0xFF000000u) == 0x81000000u; }
    static bool IsSynthPetKey(uint32_t key)   { return (key & 0xFF000000u) == 0x82000000u; }

    // Equipment classification helper defined earlier alongside WantsDraw()

    static void OpenItemDetails(uint32_t key)
    {
        if (!key) return;
        if (!SessionReadyForMenu())
        {
            NotifyMenuWaitForPortal();
            return;
        }
        s_ccSelKey = key;
        s_ccSelSetKey.clear();
        s_ccDetailScroll = true;
        if (IsSynthMountKey(key))
        {
            s_ccNav = CcNavMode::Category;
            s_ccCat = static_cast<int>(ChecklistCat::MountsPets);
            s_ccSub = 0;
        }
        else if (IsSynthPetKey(key))
        {
            s_ccNav = CcNavMode::Category;
            s_ccCat = static_cast<int>(ChecklistCat::MountsPets);
            s_ccSub = 1;
        }
        else if (const Item* it = ItemDb::Find(key))
        {
            s_ccNav = CcNavMode::Category;
            s_ccCat = static_cast<int>(Checklist::CategoryOf(*it));
            s_ccSub = Checklist::SubCategoryOf(*it);
        }
        State& st = State::Get();
        st.menuOpen = true;
        st.menuWatch = false;
    }

    static void DrawOrnamentDiamond(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
    {
        dl->AddQuad(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), col, 1.5f);
        dl->AddQuad(ImVec2(c.x, c.y - r * 0.62f), ImVec2(c.x + r * 0.62f, c.y), ImVec2(c.x, c.y + r * 0.62f), ImVec2(c.x - r * 0.62f, c.y), col, 1.2f);
        dl->AddRect(ImVec2(c.x - r * 0.48f, c.y - r * 0.48f), ImVec2(c.x + r * 0.48f, c.y + r * 0.48f), col, 0.0f, 0, 1.1f);
        dl->AddCircleFilled(c, r * 0.14f, col);
    }

    static void TabMap();
    static void TabMapSettings();
    static void TabNearby();
    static void TabNotices(Config&);
    static void TabAppearance();
    static void TabStatus();
    static void TabStacks(Config&);
    static void TabStorage(Config&);

    static void TabAdvanced(Config& c)
    {
        if (ImGui::CollapsingHeader(TR("Tags"), ImGuiTreeNodeFlags_DefaultOpen))
            TabTags(c);
        if (ImGui::CollapsingHeader(TR("Items")))
            TabItems(c);
        if (ImGui::CollapsingHeader(TR("Nearby")))
            TabNearby();
        if (ImGui::CollapsingHeader(TR("Status")))
            TabStatus();
        if (psm::Installed() && ImGui::CollapsingHeader(TR("Storage")))
            TabStorage(c);
        if (stack::Installed() && ImGui::CollapsingHeader(TR("Stacks")))
            TabStacks(c);
    }

    static void DrawSettingsArea(Config& c)
    {
        ImGui::Dummy(ImVec2(0.0f, 10.0f * g_scale));
        struct CfgPill { const char* label; int id; };
        const CfgPill pills[] = {
            { "General", 0 },
            { "Looting", 1 },
            { "Map & Pins", 2 },
            { "Notices", 3 },
            { "Advanced", 4 }
        };
        if (s_ccCfgTab < 0 || s_ccCfgTab > 4)
            s_ccCfgTab = 0;

        const float padLeft = 4.0f * g_scale;
        const float gapX = 8.0f * g_scale;
        const float btnH = 34.0f * g_scale;
        ImGui::Indent(padLeft);
        const float pillsMaxX = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
        for (size_t i = 0; i < sizeof(pills) / sizeof(pills[0]); ++i)
        {
            const char* lbl = TR(pills[i].label);
            const ImVec2 ts = ImGui::CalcTextSize(lbl);
            const float btnW = std::max(108.0f * g_scale, ts.x + 36.0f * g_scale);
            if (i > 0)
            {
                if (ImGui::GetItemRectMax().x + gapX + btnW < pillsMaxX)
                    ImGui::SameLine(0.0f, gapX);
                else
                    ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
            }
            char btnId[32];
            snprintf(btnId, sizeof btnId, "##cfg_subtab_%d", pills[i].id);
            const bool active = (s_ccCfgTab == pills[i].id);
            if (ml::ui::Widgets::DrawTopRectButton(btnId, lbl, ImVec2(btnW, btnH), g_scale, false, false, active))
                s_ccCfgTab = pills[i].id;
        }
        ImGui::Unindent(padLeft);
        ImGui::Dummy(ImVec2(0.0f, 6.0f * g_scale));
        ml::ui::Widgets::GradientDivider(g_scale, 4.0f);
        ImGui::Dummy(ImVec2(0.0f, 8.0f * g_scale));

        if (ImGui::BeginChild("##cc_cfg_body", ImVec2(0, 0), ImGuiChildFlags_None))
        {
            ImGui::PushTextWrapPos(0.0f);
            const bool isFormTab = (s_ccCfgTab == 0 || s_ccCfgTab == 1 || s_ccCfgTab == 2 || s_ccCfgTab == 3);
            const float availW = ImGui::GetContentRegionAvail().x;
            const float formW = isFormTab ? std::min(availW, 1120.0f * g_scale) : availW;
            bool formWrapOpen = false;
            if (isFormTab && formW < availW - 4.0f)
            {
                formWrapOpen = ImGui::BeginChild("##cc_cfg_form_wrap", ImVec2(formW, 0), ImGuiChildFlags_AutoResizeY);
            }
            if (!isFormTab || formW >= availW - 4.0f || formWrapOpen)
            {
                switch (s_ccCfgTab)
                {
                    case 0: TabGeneral(c); TabAppearance(); break;
                    case 1: TabLooting(c); break;
                    case 2: TabMapSettings(); break;
                    case 3: TabNotices(c); break;
                    case 4: TabAdvanced(c); break;
                    default: TabGeneral(c); TabAppearance(); break;
                }
            }
            if (isFormTab && formW < availW - 4.0f) ImGui::EndChild();
            ImGui::PopTextWrapPos();
        }
        ImGui::EndChild();
    }

    static void DrawKeyVisual(ImDrawList* dl, ImVec2 p0, ImVec2 p1, uint32_t texKey, ChecklistCat cat,
                              ImU32 fallbackCol, const Item* it, bool dimUnowned = false, bool owned = true,
                              float rounding = 4.0f, float alphaScale = 1.0f, bool spoilerHidden = false,
                              bool dimOwned = false)
    {
        const ImTextureID tex = texKey ? IconsGet(texKey) : 0;
        const ImVec2 c((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
        const float minSide = std::min(p1.x - p0.x, p1.y - p0.y);
        if (spoilerHidden && !owned)
        {
            // Subtle charcoal halo so the pitch-black "item apagado" silhouette stands out clearly
            const int ha = std::clamp(static_cast<int>(175 * alphaScale), 0, 255);
            dl->AddCircleFilled(c, minSide * 0.48f, IM_COL32(48, 44, 40, ha), 28);
        }
        if (tex)
        {
            ImU32 tint;
            if (spoilerHidden && !owned)
            {
                // Extinguished pitch-black silhouette of the real game icon ("item apagado") before discovery
                const int a = std::clamp(static_cast<int>(246 * alphaScale), 0, 255);
                tint = IM_COL32(5, 4, 4, a);
            }
            else if (dimOwned && owned)
            {
                const int a = std::clamp(static_cast<int>(155.0f * alphaScale), 0, 255);
                tint = IM_COL32(182, 188, 198, a);
            }
            else
            {
                const int base = (dimUnowned && !owned) ? 215 : 255;
                const int a    = std::clamp(static_cast<int>(((dimUnowned && !owned) ? 236 : 255) * alphaScale), 0, 255);
                tint = IM_COL32(base, base, base, a);
            }
            dl->AddImageRounded(tex, p0, p1, ImVec2(0, 0), ImVec2(1, 1), tint, rounding);
        }
        else
        {
            const float r = minSide * 0.38f;
            const ImU32 col = (spoilerHidden && !owned) ? IM_COL32(18, 16, 15, 225) : fallbackCol;
            DrawCategoryEmblem(dl, c, r, cat, col, it);
        }
        if (spoilerHidden && !owned && minSide >= 26.0f * g_scale)
        {
            // Crisp golden "?" centered over the black silhouette (matching No Spoilers showcase)
            ImFont* qFont = g_fontHead ? g_fontHead : ImGui::GetFont();
            const float qSz = std::clamp(minSide * 0.44f, 18.0f * g_scale, 46.0f * g_scale);
            const ImVec2 qs = qFont->CalcTextSizeA(qSz, FLT_MAX, 0.0f, "?");
            const ImVec2 qp(c.x - qs.x * 0.5f, c.y - qs.y * 0.52f);
            const int qa = std::clamp(static_cast<int>(242 * alphaScale), 0, 255);
            dl->AddText(qFont, qSz, ImVec2(qp.x + 1.5f, qp.y + 1.5f), IM_COL32(0, 0, 0, qa), "?");
            dl->AddText(qFont, qSz, qp, IM_COL32(214, 186, 122, qa), "?");
        }
    }

    static void DrawItemVisual(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ChecklistCat cat, ImU32 fallbackCol,
                               const Item* it, bool dimUnowned = false, bool owned = true,
                               float rounding = 4.0f, float alphaScale = 1.0f, bool spoilerHidden = false,
                               bool dimOwned = false)
    {
        DrawKeyVisual(dl, p0, p1, it ? it->key : 0, cat, fallbackCol, it, dimUnowned, owned, rounding, alphaScale, spoilerHidden, dimOwned);
    }

    static const char* ItemDisplayName(const Item* it)
    {
        if (!it) return "";
        const std::string& loc = LocPack::ItemName(it->key);
        if (!loc.empty()) return loc.c_str();
        if (IsPtLang())
        {
            const std::string& pt = Checklist::PtBrName(it->key);
            if (!pt.empty()) return pt.c_str();
        }
        return it->Label();
    }

    static const std::string& SetDisplayName(const Checklist::ItemSetEntry& s)
    {
        const std::string& loc = LocPack::SetName(s.setKey);
        if (!loc.empty()) return loc;
        if (IsPtLang() && !s.namePtBr.empty())
            return s.namePtBr;
        return s.setKey;
    }

    static const std::string& SetDisplayEffect(const Checklist::ItemSetEntry& s)
    {
        static const std::string kEmpty;
        const std::string& loc = LocPack::SetEffect(s.setKey);
        if (!loc.empty()) return loc;
        return IsPtLang() ? s.effectPtBr : kEmpty;
    }

    static std::string MountDisplayName(const Checklist::MountEntry& m)
    {
        if (const LocPack::MountLoc* ml = LocPack::FindMount(m.synthKey); ml && !ml->name.empty())
            return ml->name;
        if (IsPtLang() && !m.namePtBr.empty())
            return m.namePtBr;
        if (const Creature* cr = CreatureDb::ByCharacterKey(m.charKey); cr && !cr->name.empty())
            return cr->name;
        char buf[32];
        snprintf(buf, sizeof buf, "Mount #%u", m.charKey);
        return buf;
    }

    static std::string PetDisplayName(const Checklist::PetEntry& p)
    {
        if (const LocPack::PetLoc* pl = LocPack::FindPet(p.synthKey); pl && !pl->name.empty())
            return pl->name;
        if (IsPtLang() && !p.namePtBr.empty())
            return p.namePtBr;
        if (const Creature* cr = CreatureDb::ByCharacterKey(p.petKey); cr && !cr->name.empty())
            return cr->name;
        char buf[32];
        snprintf(buf, sizeof buf, "Pet #%u", p.petKey);
        return buf;
    }

    struct MountPetCounts
    {
        int mountsOwn = 0, mountsTot = 0;
        int petsOwn   = 0, petsTot   = 0;
    };

    static MountPetCounts CachedMountPetCounts()
    {
        static uint64_t       s_ver = UINT64_MAX;
        static MountPetCounts s_c;
        const uint64_t ver = Checklist::Version();
        if (s_ver != ver)
        {
            s_ver = ver;
            const auto& ms = Checklist::Mounts();
            const auto& ps = Checklist::Pets();
            s_c.mountsTot = static_cast<int>(ms.size());
            s_c.mountsOwn = 0;
            for (const auto& m : ms) if (Checklist::IsOwned(m.synthKey)) ++s_c.mountsOwn;
            s_c.petsTot = static_cast<int>(ps.size());
            s_c.petsOwn = 0;
            for (const auto& p : ps) if (Checklist::IsOwned(p.synthKey)) ++s_c.petsOwn;
        }
        return s_c;
    }

    static const char* TranslateCoordSource(const std::string& src)
    {
        if (src == "Expedicao") return TR("Expedition");
        if (src == "Bau")       return TR("Chest");
        if (src == "Loja")      return TR("Shop / Vendor");
        if (src == "Pesquisa")  return TR("Research");
        if (src == "Ferreiro")  return TR("Blacksmith");
        if (src == "Recuperar") return TR("Recover");
        if (src == "Missao")    return TR("Quest");
        return src.c_str();
    }

    static const Checklist::ItemSetEntry* FindSetForItem(uint32_t itemKey)
    {
        if (!itemKey) return nullptr;
        static std::unordered_map<uint32_t, const Checklist::ItemSetEntry*> s_itemToSet;
        static bool s_built = false;
        if (!s_built && !Checklist::ItemSets().empty())
        {
            s_built = true;
            for (const auto& st : Checklist::ItemSets())
                for (uint32_t pk : st.itemKeys)
                    s_itemToSet.emplace(pk, &st);
        }
        const auto it = s_itemToSet.find(itemKey);
        return (it != s_itemToSet.end()) ? it->second : nullptr;
    }

    static const char* TranslateNearbyVerdict(const char* raw)
    {
        if (!raw || !raw[0]) return "";
        if (_stricmp(raw, "worn by someone") == 0) return TR("worn by someone");
        if (strstr(raw, "chest") || strstr(raw, "container")) return TR("In chest / container");
        if (strstr(raw, "ground") || strstr(raw, "drop")) return TR("Dropped in world");
        return TR(raw);
    }

    static std::string TranslateRecipeDisplay(std::string text) { return Recipes::TranslateDisplay(std::move(text)); }

    // Dataset strings can contain localization tokens from the game UI. They
    // are useful in raw files, but aren't meaningful to a player in a tooltip.
    static std::string CleanGameKeyHints(std::string text, bool separateEffects = false)
    {
        size_t pos = 0;
        while ((pos = text.find("{Key:", pos)) != std::string::npos)
        {
            const size_t end = text.find('}', pos + 5);
            if (end == std::string::npos) break;
            const bool inParens = pos > 0 && text[pos - 1] == '(';
            const size_t closeParen = inParens ? text.find(')', end + 1) : std::string::npos;
            const size_t trailing = inParens && closeParen != std::string::npos
                ? text.find_first_not_of(" \t", end + 1) : std::string::npos;
            if (inParens && closeParen != std::string::npos && trailing == closeParen)
            {
                text.erase(pos - 1, closeParen - pos + 2);
                pos = pos > 0 ? pos - 1 : 0;
            }
            else
            {
                text.erase(pos, end - pos + 1);
                if (inParens && pos < text.size() && text[pos] == ' ') text.erase(pos, 1);
            }
        }

        if (separateEffects)
        {
            size_t p = 0;
            while ((p = text.find(" | ", p)) != std::string::npos)
            {
                text.replace(p, 3, "\n");
                ++p;
            }
        }
        else
        {
            size_t p = 0;
            while ((p = text.find("  ", p)) != std::string::npos) text.erase(p, 1);
        }
        while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.erase(text.begin());
        while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.pop_back();
        return text;
    }

    using RecipeIngredient = Recipes::Ingredient;

    static long long OwnedIngredientCount(uint32_t key, const std::string& tagSpec,
                                            long long* outBagOnly = nullptr,
                                            std::vector<std::pair<uint32_t, long long>>* outExamples = nullptr)
    {
        if (key)
        {
            if (outBagOnly) *outBagOnly = Checklist::BagOnlyCount(key);
            if (outExamples) outExamples->clear();
            return Checklist::BagCount(key);
        }
        if (!tagSpec.empty())
            return Checklist::TagCount(tagSpec, outBagOnly, outExamples);
        if (outBagOnly) *outBagOnly = 0;
        if (outExamples) outExamples->clear();
        return 0;
    }

    using ParsedRecipe = Recipes::Parsed;
    static std::vector<ParsedRecipe> ParseRecipesString(const std::string& fullRec) { return Recipes::Parse(fullRec); }

    static bool DrawIngredientChip(const char* uidPrefix, const std::string& ingName,
                                   uint32_t itemKey, const std::string& tagSpec, int need,
                                   bool sameLineIfFits, float wrapLimitX, float padX, float padY, float rounding)
    {
        long long bagOnly = 0;
        std::vector<std::pair<uint32_t, long long>> examples;
        const long long have = OwnedIngredientCount(itemKey, tagSpec, &bagOnly, &examples);
        const long long inChest = std::max(0LL, have - bagOnly);
        const bool trackable = (itemKey != 0 || !tagSpec.empty());
        const bool hasAll = trackable && (have >= need);

        char lbl[160];
        if (trackable) snprintf(lbl, sizeof lbl, "%s (%lld/%d)##%s", ingName.c_str(), have, need, uidPrefix);
        else           snprintf(lbl, sizeof lbl, "%s (x%d)##%s", ingName.c_str(), need, uidPrefix);

        if (sameLineIfFits)
        {
            const char* hh = strstr(lbl, "##");
            const ImVec2 ts = hh ? ImGui::CalcTextSize(lbl, hh) : ImGui::CalcTextSize(lbl);
            if (ImGui::GetItemRectMax().x + ts.x + (padX * 2.0f + 2.0f) * g_scale + ImGui::GetStyle().ItemSpacing.x <= wrapLimitX)
                ImGui::SameLine();
        }

        const ImVec4 chipBg = hasAll
            ? ImVec4(0.14f, 0.36f, 0.21f, 0.96f)
            : ImVec4(0.22f, 0.08f, 0.09f, 0.96f);
        const ImVec4 chipBd = hasAll
            ? ImVec4(0.36f, 0.86f, 0.54f, 0.96f)
            : ImVec4(0.92f, 0.22f, 0.22f, 0.98f);

        const bool pressed = PrettyButton(lbl, hasAll, &chipBg, padX, padY, rounding, &chipBd);
        if (ImGui::BeginItemTooltip())
        {
            ImGui::TextColored(hasAll ? kGood : ImVec4(0.96f, 0.44f, 0.44f, 1.0f),
                               "%s (%lld/%d)", ingName.c_str(), have, need);
            if (trackable)
            {
                ImGui::TextDisabled("%s: %lld  |  %s: %lld",
                                    TR("In bag"), bagOnly, TR("In chest"), inChest);
            }
            if (!tagSpec.empty())
            {
                ImGui::TextDisabled("%s", TR("Accepts any matching item of this category"));
                const size_t lim = std::min<size_t>(4, examples.size());
                for (size_t ei = 0; ei < lim; ++ei)
                {
                    if (const Item* ex = ItemDb::Find(examples[ei].first))
                        ImGui::BulletText("%s x%lld", ItemDisplayName(ex), examples[ei].second);
                }
            }
            ImGui::EndTooltip();
        }
        return pressed;
    }

    static std::string ExtractEquipmentCraftRecipe(uint32_t key) { return Recipes::ExtractCraftRecipe(key); }

    // Evaluates best recipe readiness across alternatives: returns true when at least one recipe has all ingredients.
    static bool BestRecipeReadiness(const std::vector<ParsedRecipe>& prs, int* outBestHave, int* outBestTotal)
    {
        if (outBestHave) *outBestHave = 0;
        if (outBestTotal) *outBestTotal = 0;
        float bestRatio = -1.0f;
        int bestH = 0, bestT = 0;
        bool anyReady = false;
        for (const ParsedRecipe& pr : prs)
        {
            if (pr.ings.empty()) continue;
            int h = 0;
            const int t = static_cast<int>(pr.ings.size());
            for (const RecipeIngredient& ri : pr.ings)
            {
                if ((ri.key || !ri.tagSpec.empty()) && OwnedIngredientCount(ri.key, ri.tagSpec) >= ri.need)
                    ++h;
            }
            if (h == t) anyReady = true;
            const float ratio = static_cast<float>(h) / static_cast<float>(t);
            if (ratio > bestRatio || (ratio == bestRatio && t < bestT))
            {
                bestRatio = ratio;
                bestH = h;
                bestT = t;
            }
        }
        if (outBestHave) *outBestHave = bestH;
        if (outBestTotal) *outBestTotal = bestT;
        return anyReady;
    }

    static bool BestRecipeReadiness(const std::string& recipesStr, int* outBestHave, int* outBestTotal)
    {
        return BestRecipeReadiness(ParseRecipesString(recipesStr), outBestHave, outBestTotal);
    }

    struct BestiaryDrop
    {
        uint32_t    itemKey = 0;
        std::string rate;
        std::string methods;
    };
    struct BestiaryEntry
    {
        std::string               name;
        std::string               loName;
        std::vector<BestiaryDrop> drops;
    };

    static std::vector<std::pair<std::string, std::string>> ParseBestiaryEnemyNames(const char* body)
    {
        std::vector<std::pair<std::string, std::string>> out;
        if (!body || !body[0]) return out;
        const std::string text(body);
        size_t cur = 0;
        while (cur < text.size())
        {
            size_t comma = text.find(',', cur);
            if (comma == std::string::npos) comma = text.size();
            std::string token = text.substr(cur, comma - cur);
            cur = (comma < text.size()) ? comma + 1 : comma;
            while (!token.empty() && token.front() == ' ') token.erase(token.begin());
            while (!token.empty() && token.back() == ' ') token.pop_back();
            if (token.empty() || token.front() == '+') continue;

            std::string rate;
            if (token.back() == ')')
            {
                const size_t lp = token.rfind(" (");
                if (lp != std::string::npos)
                {
                    rate = token.substr(lp + 2, token.size() - lp - 3);
                    token.resize(lp);
                    while (!token.empty() && token.back() == ' ') token.pop_back();
                }
            }
            if (!token.empty()) out.emplace_back(std::move(token), std::move(rate));
        }
        return out;
    }

    static const std::vector<BestiaryEntry>& GetBestiaryDb()
    {
        static std::vector<BestiaryEntry> s_entries;
        static size_t s_builtSz = 0;
        static uint64_t s_builtLocVer = UINT64_MAX;
        const auto& catList = Checklist::Catalog();
        const uint64_t curLocVer = LocPack::Version();
        if (s_builtSz != catList.size() || s_builtLocVer != curLocVer)
        {
            s_builtSz = catList.size();
            s_builtLocVer = curLocVer;
            s_entries.clear();
            std::unordered_map<std::string, size_t> byEnemy;
            for (const CachedItemMeta& m : catList)
            {
                if (!m.item) continue;
                const std::string& src = Checklist::SourcesOf(m.item->key);
                static const struct { const char* prefix; const char* label; } kBestiarySources[] = {
                    { "Dropa de: ", "Drop" }, { "Furtar: ", "Steal" }, { "Esfolar: ", "Skinning" }
                };
                for (const auto& source : kBestiarySources)
                {
                    size_t p = src.find(source.prefix);
                    if (p == std::string::npos) continue;
                    p += strlen(source.prefix);
                    const size_t endSeg = src.find('|', p);
                    const std::string seg = (endSeg == std::string::npos) ? src.substr(p) : src.substr(p, endSeg - p);
                    const auto enemies = ParseBestiaryEnemyNames(seg.c_str());
                    for (const auto& [rawTok, rate] : enemies)
                    {
                        const std::string locTok = LocPack::CopyEnemyName(rawTok);
                        const std::string& tok = locTok.empty() ? rawTok : locTok;
                        const std::string lo = Lower(tok.c_str());
                        auto it = byEnemy.find(lo);
                        if (it == byEnemy.end())
                        {
                            byEnemy.emplace(lo, s_entries.size());
                            it = byEnemy.find(lo);
                            s_entries.push_back({ tok, lo, {} });
                        }
                        auto& drops = s_entries[it->second].drops;
                        auto drop = std::find_if(drops.begin(), drops.end(), [&](const BestiaryDrop& d) { return d.itemKey == m.item->key; });
                        if (drop == drops.end())
                            drops.push_back({ m.item->key, rate, source.label });
                        else
                        {
                            if (drop->rate.empty() && !rate.empty()) drop->rate = rate;
                            if (drop->methods.find(source.label) == std::string::npos)
                                drop->methods += drop->methods.empty() ? source.label : std::string(" / ") + source.label;
                        }
                    }
                }
            }
            for (auto& e : s_entries)
            {
                std::sort(e.drops.begin(), e.drops.end(), [](const BestiaryDrop& a, const BestiaryDrop& b) {
                    const Item* ia = ItemDb::Find(a.itemKey);
                    const Item* ib = ItemDb::Find(b.itemKey);
                    const int ta = ia ? ia->tier : 0;
                    const int tb = ib ? ib->tier : 0;
                    if (ta != tb) return ta > tb;
                    return _stricmp(ia ? ItemDisplayName(ia) : "", ib ? ItemDisplayName(ib) : "") < 0;
                });
            }
            std::sort(s_entries.begin(), s_entries.end(), [](const BestiaryEntry& a, const BestiaryEntry& b) {
                if (a.drops.size() != b.drops.size()) return a.drops.size() > b.drops.size();
                return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
            });
        }
        return s_entries;
    }

    struct GoalAggMat
    {
        uint32_t    key = 0;
        std::string tagSpec;
        std::string name;
        int         need = 0;
    };

    static std::vector<GoalAggMat> ComputeGoalMaterials()
    {
        EnsureWishlistLoaded();
        std::vector<std::pair<uint32_t, int>> targets;
        targets.reserve(s_wishlistGoals.size());
        for (const WishlistGoal& g : s_wishlistGoals)
            targets.emplace_back(g.key, std::max(1, g.qty));

        CraftGraph::Limits lim{};
        lim.maxDepth = s_expandSubRecipes ? 4 : 1;
        lim.includeSatisfied = true;
        const std::vector<CraftGraph::RawNeed> raw = CraftGraph::BuildBatchLive(targets, lim);

        std::vector<GoalAggMat> out;
        out.reserve(raw.size());
        for (const CraftGraph::RawNeed& r : raw)
        {
            out.push_back({ r.key, r.tagSpec, r.name, static_cast<int>(std::min<long long>(r.need, INT_MAX)) });
        }
        return out;
    }

    // Live bag/storage counts (Checklist::BagCount / TagCount) are refreshed by ObserveInventoryCounts
    // WITHOUT bumping Checklist::Version(). Anything derived from owned counts therefore also keys on a
    // coarse time epoch so it stays live without being recomputed every frame.
    static constexpr ULONGLONG kWishBagEpochMs = 500;
    static uint64_t WishBagEpoch() { return GetTickCount64() / kWishBagEpochMs; }

    // Shared cache of ComputeGoalMaterials() for the Wishlist tab and SyncGoalNeedsIfDirty().
    // Key: (s_wishlistVersion, Checklist::Version(), s_expandSubRecipes). Catalog size is included because
    // Recipes::BuildIndex() rebuilds on catalog growth without a version bump; the bag epoch is only
    // added while sub-recipe expansion is on (CraftGraph reads Checklist::BagCount).
    struct WishAggKey
    {
        uint64_t wishVer  = 0;
        uint64_t chkVer   = UINT64_MAX;
        uint64_t bagEpoch = 0;
        size_t   catSize  = 0;
        bool     expand   = false;
        bool operator==(const WishAggKey& o) const
        {
            return wishVer == o.wishVer && chkVer == o.chkVer && bagEpoch == o.bagEpoch &&
                   catSize == o.catSize && expand == o.expand;
        }
    };
    static std::vector<GoalAggMat> s_wishAggMats;
    static WishAggKey              s_wishAggKey;
    static uint64_t                s_wishAggStamp = 0; // bumped on every recompute (dependents key on it)

    static const std::vector<GoalAggMat>& GetWishAggMats()
    {
        EnsureWishlistLoaded();
        WishAggKey k;
        k.wishVer  = s_wishlistVersion;
        k.chkVer   = Checklist::Version();
        k.expand   = s_expandSubRecipes;
        k.bagEpoch = s_expandSubRecipes ? WishBagEpoch() : 0;
        k.catSize  = Checklist::Catalog().size();
        if (!(k == s_wishAggKey))
        {
            s_wishAggMats = ComputeGoalMaterials();
            s_wishAggKey  = k;
            ++s_wishAggStamp;
        }
        return s_wishAggMats;
    }

    static void SyncGoalNeedsIfDirty()
    {
        EnsureWishlistLoaded();
        const std::vector<GoalAggMat>& agg = GetWishAggMats();
        static uint64_t s_lastSyncedStamp = 0;
        if (s_lastSyncedStamp == s_wishAggStamp) return;
        s_lastSyncedStamp = s_wishAggStamp;
        std::vector<Checklist::GoalNeedEntry> entries;
        entries.reserve(agg.size());
        for (const GoalAggMat& am : agg)
            entries.push_back({ am.key, am.tagSpec, am.need });
        SyncGoalNeedsToChecklist(entries);
    }

    static void CancelTrackedItem(uint32_t key)
    {
        if (!key) return;
        const bool stopsRoute = s_routeActive && std::any_of(s_routeStops.begin() + std::min(s_routeIdx, s_routeStops.size()),
                                                              s_routeStops.end(),
                                                              [key](const RouteStop& stop) { return stop.key == key; });
        if (stopsRoute)
        {
            const std::vector<MapPin> routePins = MapPins::Snapshot();
            for (const RouteStop& stop : s_routeStops)
                for (const MapPin& pin : routePins)
                    if (stop.key && pin.itemKey == stop.key) MapPins::RemovePin(pin.id);
            StopChainRoute();
        }
        for (const MapPin& pin : MapPins::Snapshot())
            if (pin.itemKey == key) MapPins::RemovePin(pin.id);
        if (Checklist::TrackedKey() == key) Checklist::SetTrackedKey(0);
        events::ClearWorldMapDestination();
    }

    static bool PinAndNavigateItem(uint32_t key)
    {
        if (!key) return false;
        const Item* it = ItemDb::Find(key);
        const char* dispName = it ? ItemDisplayName(it) : TR("Target");
        const char* note = it ? it->klass.c_str() : "";
        float px = 0.0f, py = 0.0f, pz = 0.0f;
        bool hasC = false;
        static loot::Nearby s_navNear[loot::kNearbyRows];
        const int nn = loot::CopyNearby(s_navNear, loot::kNearbyRows);
        for (int i = 0; i < nn; ++i)
        {
            if (s_navNear[i].itemKey == key)
            {
                px = s_navNear[i].x; py = s_navNear[i].y; pz = s_navNear[i].z;
                hasC = true;
                break;
            }
        }
        if (!hasC)
        {
            Checklist::ItemCoord ic;
            if (Checklist::CoordsOf(key, &ic))
            {
                px = ic.x; py = ic.y; pz = ic.z;
                hasC = true;
            }
        }
        if (!hasC) return false;
        const uint32_t pid = MapPins::AddPin(px, py, pz, PinKind::Collectible, key, dispName, note, 4.0f);
        if (pid)
        {
            MapPins::FollowPin(pid);
            Checklist::SetTrackedKey(key);
        }
        events::SetWorldMapPin(px, py, pz, 0);
        return true;
    }

    static void DrawCardContextPopup(const char* popupId, const Item* it, bool spoilHide,
                                     bool owned, bool isTrk, const loot::Nearby* nearHit)
    {
        if (!it || !ImGui::BeginPopupContextItem(popupId)) return;
        if (!spoilHide)
        {
            const bool wOn = IsWishlisted(it->key);
            if (ImGui::MenuItem(wOn ? TR("Remove from goals") : TR("Pin in goals")))
                ToggleWishlist(it->key);
        }
        if (ImGui::MenuItem(owned ? TR("Unmark owned") : TR("Mark as owned")))
            Checklist::CycleManual(it->key);
        if (ImGui::MenuItem(isTrk ? TR("Untrack") : TR("Track on top bar")))
            Checklist::SetTrackedKey(isTrk ? 0 : it->key);
        Checklist::ItemCoord cChk{};
        if (!spoilHide && (nearHit || Checklist::CoordsOf(it->key, &cChk)))
        {
            if (ImGui::MenuItem(TR("Guide on map")))
                PinAndNavigateItem(it->key);
        }
        if (!spoilHide)
        {
            const bool isCmp = (s_compareKey == it->key);
            if (ImGui::MenuItem(isCmp ? TR("Clear comparison") : TR("Pin to compare")))
                s_compareKey = isCmp ? 0 : it->key;
        }
        ImGui::EndPopup();
    }

    static void DrawItemRecipeTooltipBody(const Item* it, const std::string& fullRec)
    {
        if (fullRec.empty()) return;
        const Recipes::Entry* recEntry = it ? Recipes::Find(it->key) : nullptr;
        const std::vector<ParsedRecipe> parsedFallback = recEntry ? std::vector<ParsedRecipe>{} : ParseRecipesString(fullRec);
        const std::vector<ParsedRecipe>& prs = recEntry ? recEntry->parsed : parsedFallback;

        int bh = 0, bt = 0;
        const bool isRdy = BestRecipeReadiness(prs, &bh, &bt);
        Recipes::Evaluation ev{};
        const long long sellVal = (it && it->value > 0) ? it->value : 0;
        const bool hasEcon = Recipes::EvaluateParsedLive(prs, sellVal, &ev);
        const long long bestProfit = ev.profitPerUnit;
        const int maxBatch = ev.craftable;

        ImGui::Spacing();
        if (bt > 0)
        {
            if (isRdy)
                ImGui::TextColored(kGood, "%s x%d  (%d/%d %s)", TR("READY"), std::max(1, maxBatch), bh, bt, TR("mat."));
            else
                ImGui::TextColored(kWarn, "%s: %d/%d %s", TR("Crafting"), bh, bt, TR("mat."));
        }

        const size_t maxShowRec = std::min<size_t>(3, prs.size());
        for (size_t riIdx = 0; riIdx < maxShowRec; ++riIdx)
        {
            const ParsedRecipe& pr = prs[riIdx];
            if (riIdx > 0) ImGui::Separator();
            if (!pr.station.empty())
            {
                if (!pr.note.empty())
                    ImGui::TextColored(kGold, "%s %s", pr.station.c_str(), pr.note.c_str());
                else
                    ImGui::TextColored(kGold, "%s", pr.station.c_str());
            }
            long long matCost = 0;
            int recBatch = pr.ings.empty() ? 0 : INT_MAX;
            for (const RecipeIngredient& ri : pr.ings)
            {
                long long unitVal = 0;
                if (ri.key)
                {
                    if (const Item* ii = ItemDb::Find(ri.key))
                        if (ii->value > 0) { unitVal = ii->value; matCost += unitVal * ri.need; }
                }
                const long long have = OwnedIngredientCount(ri.key, ri.tagSpec);
                const bool trackable = (ri.key != 0 || !ri.tagSpec.empty());
                const bool ok = trackable && (have >= ri.need);
                recBatch = std::min(recBatch, ri.need > 0 ? static_cast<int>(have / ri.need) : 0);
                if (trackable)
                    ImGui::TextColored(ok ? kGood : kWarn, "  - %s: %lld/%d", ri.name.c_str(), have, ri.need);
                else
                    ImGui::TextColored(kTextDim, "  - %s x%d", ri.name.c_str(), ri.need);
            }
            if (recBatch == INT_MAX) recBatch = 0;
            if (!pr.ings.empty() && (sellVal > 0 || matCost > 0))
            {
                char sellBuf[48], costBuf[48], profBuf[64];
                FormatReadableCopper(sellVal, sellBuf, sizeof sellBuf, false, false);
                FormatReadableCopper(matCost, costBuf, sizeof costBuf, false, false);
                const long long netProf = sellVal - matCost;
                FormatReadableCopper(netProf, profBuf, sizeof profBuf, true, true);
                ImGui::TextDisabled("%s: %s \xC2\xB7 %s: %s", TR("List price"), sellBuf, TR("Materials"), costBuf);
                ImGui::TextColored(netProf > 0 ? kGood : (netProf < 0 ? kWarn : kTextDim), "%s", profBuf);
            }
        }
        if (prs.empty() && hasEcon)
        {
            ImGui::PushTextWrapPos(380.0f * g_scale);
            ImGui::TextColored(kGold, "%s", TranslateRecipeDisplay(fullRec).c_str());
            ImGui::PopTextWrapPos();
            if (bestProfit != 0)
            {
                char profBuf[64];
                FormatReadableCopper(bestProfit, profBuf, sizeof profBuf, true, true);
                ImGui::TextColored(bestProfit > 0 ? kGood : kWarn, "%s", profBuf);
            }
        }
    }

    static const std::string& ItemLoreDesc(uint32_t key)
    {
        const std::string& loc = LocPack::ItemDesc(key);
        if (!loc.empty()) return loc;
        if (IsPtLang())
            return Checklist::PtBrDesc(key);
        static const std::string kEmpty;
        return kEmpty;
    }

    static void FormatDist(float meters, char* out, size_t n)
    {
        if (meters >= 1000.0f) snprintf(out, n, "%.1f km", meters / 1000.0f);
        else                   snprintf(out, n, "%.0f m", meters);
    }

    static void CycleSidebarNav(int delta)
    {
        if (delta == 0) return;
        const int catCount = static_cast<int>(ChecklistCat::Count);
        // Flat index: 0=Overview, 1=MyCollection, 2..(2+catCount-1)=Category(ci),
        // then History, BagStorage, Bestiary, Wishlist, MapView, SettingsView.
        const int totalSlots = 2 + catCount + 8;
        int cur = 0;
        switch (s_ccNav)
        {
        case CcNavMode::Overview:     cur = 0; break;
        case CcNavMode::MyCollection: cur = 1; break;
        case CcNavMode::Category:     cur = 2 + std::clamp(s_ccCat, 0, catCount - 1); break;
        case CcNavMode::History:      cur = 2 + catCount + 0; break;
        case CcNavMode::BagStorage:   cur = 2 + catCount + 1; break;
        case CcNavMode::Bestiary:     cur = 2 + catCount + 2; break;
        case CcNavMode::Wishlist:     cur = 2 + catCount + 3; break;
        case CcNavMode::MapView:      cur = 2 + catCount + 4; break;
        case CcNavMode::CraftProfit:  cur = 2 + catCount + 5; break;
        case CcNavMode::Bonds:        cur = 2 + catCount + 6; break;
        case CcNavMode::SettingsView: cur = 2 + catCount + 7; break;
        }
        cur = (cur + delta % totalSlots + totalSlots) % totalSlots;
        if (cur == 0) { s_ccNav = CcNavMode::Overview; }
        else if (cur == 1) { s_ccNav = CcNavMode::MyCollection; }
        else if (cur < 2 + catCount) { s_ccNav = CcNavMode::Category; s_ccCat = cur - 2; s_ccSub = -1; }
        else
        {
            const int tail = cur - (2 + catCount);
            static constexpr CcNavMode kTail[] = {
                CcNavMode::History, CcNavMode::BagStorage, CcNavMode::Bestiary,
                CcNavMode::Wishlist, CcNavMode::MapView, CcNavMode::CraftProfit,
                CcNavMode::Bonds, CcNavMode::SettingsView
            };
            s_ccNav = kTail[tail];
        }
    }

    // ---- Sprint 1B views --------------------------------------------------------------------------

    static void SelectItemForDetails(uint32_t key)
    {
        s_ccSelKey = key;
        s_ccSelSetKey.clear();
        s_ccDetailScroll = true;
    }

    // Craft Lucrativo: every craftable product ordered by profit. The numbers come from
    // Recipes::ProfitScan(), which is memoized on Checklist::Version(): nothing here recomputes per frame.
    static void DrawCraftProfitView()
    {
        Section(TR("Profitable Craft"));
        ImGui::TextColored(kTextDim, "%s", TR("List price estimate: product list price minus the list price of its ingredients. Shops pay less than the list price."));

        if (!State::Get().dataReady.load(std::memory_order_acquire))
        {
            ImGui::TextDisabled("%s", TR("Loading item data..."));
            return;
        }
        Recipes::BuildIndex();

        static char s_cpQuery[64] = "";
        static bool s_cpReadyOnly = false;
        static bool s_cpByTotal   = false;
        ml::ui::Widgets::SearchInput("##cp_search", TR("Search craftable item..."), s_cpQuery, sizeof s_cpQuery,
                                     ImGui::GetContentRegionAvail().x, g_scale, false);
        if (ml::ui::Widgets::FilterChip(TR("Ready to craft"), s_cpReadyOnly, ImGui::ColorConvertFloat4ToU32(kGold), g_scale, 10.0f, 4.0f))
            s_cpReadyOnly = !s_cpReadyOnly;
        ImGui::SameLine();
        if (ml::ui::Widgets::FilterChip(TR("Sort by total profit"), s_cpByTotal, ImGui::ColorConvertFloat4ToU32(kGold), g_scale, 10.0f, 4.0f))
            s_cpByTotal = !s_cpByTotal;
        ml::ui::Widgets::GradientDivider(g_scale, 3.0f);

        const auto& scan = Recipes::ProfitScan();
        static std::vector<const Recipes::ProfitRow*> s_cpRows;
        static uint64_t    s_cpGen = UINT64_MAX;
        static std::string s_cpLastQ;
        static bool        s_cpLastReady = false, s_cpLastTotal = false;
        const std::string q = Lower(s_cpQuery);
        if (s_cpGen != Recipes::ScanGeneration() || q != s_cpLastQ || s_cpLastReady != s_cpReadyOnly || s_cpLastTotal != s_cpByTotal)
        {
            s_cpGen = Recipes::ScanGeneration();
            s_cpLastQ = q;
            s_cpLastReady = s_cpReadyOnly;
            s_cpLastTotal = s_cpByTotal;
            s_cpRows.clear();
            for (const Recipes::ProfitRow& r : scan)
            {
                if (r.profitPerUnit <= 0) break; // scan is sorted by profit/unit: nothing lucrative remains
                if (s_cpReadyOnly && r.craftableCount <= 0) continue;
                if (!q.empty())
                {
                    const Item* it = ItemDb::Find(r.key);
                    if (!it || (!Contains(ItemDisplayName(it), q) && !Contains(it->name, q) && !Contains(it->stringKey, q))) continue;
                }
                s_cpRows.push_back(&r);
            }
            if (s_cpByTotal)
                std::stable_sort(s_cpRows.begin(), s_cpRows.end(), [](const Recipes::ProfitRow* a, const Recipes::ProfitRow* b) {
                    return a->profitTotal > b->profitTotal;
                });
        }

        ImGui::TextDisabled("%s: %d", TR("Profitable crafts"), static_cast<int>(s_cpRows.size()));
        if (s_cpRows.empty())
        {
            ml::ui::Widgets::DrawEmptyState(TR("Profitable crafts"), TR("Nothing profitable matches the current filters."), g_fontSub, g_scale, 130.0f);
            return;
        }
        if (ImGui::BeginChild("##cp_scroll", ImVec2(0, 0), ImGuiChildFlags_None))
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float rowH = 38.0f * g_scale;
            const float gap  = 4.0f * g_scale;
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(s_cpRows.size()), rowH + gap);
            while (clipper.Step())
            {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                {
                    const Recipes::ProfitRow& r = *s_cpRows[i];
                    const Item* it = ItemDb::Find(r.key);
                    if (!it) continue;
                    ImGui::PushID(static_cast<int>(r.key));
                    const ImVec2 p0 = ImGui::GetCursorScreenPos();
                    const float w = ImGui::GetContentRegionAvail().x;
                    const ImVec2 p1(p0.x + w, p0.y + rowH);
                    if (ImGui::InvisibleButton("##cprow", ImVec2(w, rowH)))
                        SelectItemForDetails(r.key);
                    const bool hov = ImGui::IsItemHovered();
                    const bool sel = (s_ccSelKey == r.key);
                    dl->AddRectFilled(p0, p1, IM_COL32(14, 16, 21, 244), 4.0f * g_scale);
                    ml::ui::Widgets::DrawTexturedObsidianPanorama(dl, ImVec2(p0.x + 1.0f, p0.y + 1.0f), ImVec2(p1.x - 1.0f, p1.y - 1.0f),
                                                                  static_cast<int>(r.key & 0xFFFFu), IM_COL32(232, 236, 244, 216), g_scale);
                    if (hov || sel)
                        dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(kGold.x, kGold.y, kGold.z, sel ? 0.16f : 0.08f)), 4.0f * g_scale);
                    dl->AddRect(p0, p1, sel ? ImGui::ColorConvertFloat4ToU32(kGold) : ImGui::ColorConvertFloat4ToU32(hov ? ml::ui::Tokens::kHairlineHi : ml::ui::Tokens::kHairline),
                                4.0f * g_scale, 0, sel ? 1.5f * g_scale : 1.0f * g_scale);
                    ml::ui::Widgets::DrawRarityAccentBar(dl, p0, p1, it->tier, g_scale);
                    DrawKeyVisual(dl, ImVec2(p0.x + 4.0f * g_scale, p0.y + 4.0f * g_scale),
                                  ImVec2(p0.x + rowH - 4.0f * g_scale, p1.y - 4.0f * g_scale), r.key,
                                  ChecklistCat::Gear, TierColor(it->tier), it, false, true, 4.0f, 1.0f, false);

                    char right[160], profit[64], total[64];
                    FormatReadableCopper(r.profitPerUnit, profit, sizeof profit, true, false);
                    if (r.craftableCount > 0)
                    {
                        FormatReadableCopper(r.profitTotal, total, sizeof total, true, false);
                        snprintf(right, sizeof right, "x%d  \xC2\xB7  %s / %s  \xC2\xB7  %s", r.craftableCount, profit, TR("unit"), total);
                    }
                    else
                        snprintf(right, sizeof right, "%s / %s", profit, TR("unit"));
                    const ImVec2 rs = ImGui::CalcTextSize(right);
                    const float tx = p0.x + rowH + 4.0f * g_scale;
                    const float rx = std::max(tx + 40.0f * g_scale, p1.x - rs.x - 10.0f * g_scale);
                    dl->PushClipRect(ImVec2(tx, p0.y), ImVec2(rx - 6.0f * g_scale, p1.y), true);
                    dl->AddText(ImVec2(tx, p0.y + 4.0f * g_scale), TierColor(it->tier), ItemDisplayName(it));
                    char sub[96];
                    snprintf(sub, sizeof sub, "%s%s", r.partialCost ? "~ " : "", TR("List price"));
                    dl->AddText(ImVec2(tx, p0.y + rowH * 0.5f + 1.0f * g_scale), ImGui::ColorConvertFloat4ToU32(kTextDim), sub);
                    dl->PopClipRect();
                    dl->AddText(ImVec2(rx, p0.y + (rowH - rs.y) * 0.5f),
                                ImGui::ColorConvertFloat4ToU32(r.craftableCount > 0 ? kGood : kGold), right);
                    if (hov && ImGui::BeginTooltip())
                    {
                        char a[64], b[64];
                        FormatReadableCopper(r.productValue, a, sizeof a, false, false);
                        FormatReadableCopper(r.costPerUnit, b, sizeof b, false, false);
                        ImGui::TextColored(kGold, "%s", ItemDisplayName(it));
                        ImGui::TextDisabled("%s: %s", TR("List price"), a);
                        ImGui::TextDisabled("%s: %s%s", TR("Materials"), b, r.partialCost ? " (+?)" : "");
                        ImGui::EndTooltip();
                    }
                    ImGui::PopID();
                }
            }
        }
        ImGui::EndChild();
    }

    // Compact Codex-style farm panel: session time, items/hour, copper/hour, top loot and a reset button.
    static void DrawFarmPanel()
    {
        const loot::SessionStats ss = loot::GetSessionStats();
        const FarmStats::Rates rt = FarmStats::Compute(ss.startedAtMs, GetTickCount(), ss.totalItems, ss.totalValueCopper);
        ml::ui::Widgets::SectionCardBegin("hist_sess_card", TR("Session Farm & Yield"), TR("Estimated at list price"), g_fontSub, g_scale);

        char dur[32];
        snprintf(dur, sizeof dur, "%02u:%02u:%02u", rt.elapsedSec / 3600u, (rt.elapsedSec / 60u) % 60u, rt.elapsedSec % 60u);
        char perItems[40] = "--", perCopper[64] = "--";
        if (rt.ratesValid)
        {
            snprintf(perItems, sizeof perItems, "%lld", rt.itemsPerHour);
            FormatReadableCopper(rt.copperPerHour, perCopper, sizeof perCopper, false, false);
        }
        char totCopper[64];
        FormatReadableCopper(ss.totalValueCopper, totCopper, sizeof totCopper, false, false);

        auto stat = [&](const char* label, const char* value, const char* sub) {
            ImGui::BeginGroup();
            ImGui::TextColored(kTextDim, "%s", label);
            ImGui::TextColored(kGold, "%s", value);
            if (sub && sub[0]) ImGui::TextDisabled("%s", sub);
            ImGui::EndGroup();
        };
        char subItems[48], subCopper[96];
        snprintf(subItems, sizeof subItems, "%ld %s", ss.totalItems, TR("looted"));
        snprintf(subCopper, sizeof subCopper, "%s: %s", TR("Total"), totCopper);
        stat(TR("Active time"), dur, ss.newDiscoveries > 0 ? nullptr : "");
        ImGui::SameLine(0.0f, 28.0f * g_scale);
        stat(TR("Items/hour"), perItems, subItems);
        ImGui::SameLine(0.0f, 28.0f * g_scale);
        stat(TR("Copper/hour (list price)"), perCopper, subCopper);
        if (ss.newDiscoveries > 0)
        {
            ImGui::SameLine(0.0f, 28.0f * g_scale);
            char nd[16];
            snprintf(nd, sizeof nd, "%d", ss.newDiscoveries);
            stat(TR("New found"), nd, "");
        }
        if (!rt.ratesValid)
            ImGui::TextDisabled("%s", TR("Rates appear after the first few seconds of the session."));

        ml::ui::Widgets::GradientDivider(g_scale, 4.0f);
        if (ss.topCount <= 0)
            ml::ui::Widgets::DrawEmptyState(TR("Session Farm & Yield"), TR("Nothing looted yet this session."), g_fontSub, g_scale, 76.0f);
        for (int ti = 0; ti < ss.topCount && ti < 8; ++ti)
        {
            const loot::TopLootRow& tr = ss.top[ti];
            const Item* it = tr.itemKey ? ItemDb::Find(tr.itemKey) : nullptr;
            ImGui::PushID(ti + 98200);
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const float rowH = 24.0f * g_scale;
            const float w = ImGui::GetContentRegionAvail().x;
            if (ImGui::InvisibleButton("##toploot", ImVec2(w, rowH)) && tr.itemKey)
                SelectItemForDetails(tr.itemKey);
            const bool hov = ImGui::IsItemHovered();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            if (hov) dl->AddRectFilled(p0, ImVec2(p0.x + w, p0.y + rowH), IM_COL32(230, 209, 171, 12), 4.0f * g_scale);
            const int tier = it ? it->tier : 0;
            if (tr.itemKey)
                DrawKeyVisual(dl, ImVec2(p0.x + 2.0f * g_scale, p0.y + 2.0f * g_scale),
                              ImVec2(p0.x + rowH - 2.0f * g_scale, p0.y + rowH - 2.0f * g_scale), tr.itemKey,
                              ChecklistCat::Materials, TierColor(tier), it, false, true, 3.0f, 1.0f, false);
            char right[96], val[48];
            FormatReadableCopper(tr.totalCopper, val, sizeof val, false, false);
            snprintf(right, sizeof right, "x%ld  \xC2\xB7  %s", tr.count, val);
            const ImVec2 rs = ImGui::CalcTextSize(right);
            const float tx = p0.x + rowH + 6.0f * g_scale;
            dl->PushClipRect(ImVec2(tx, p0.y), ImVec2(p0.x + w - rs.x - 12.0f * g_scale, p0.y + rowH), true);
            dl->AddText(ImVec2(tx, p0.y + (rowH - ImGui::GetTextLineHeight()) * 0.5f), TierColor(tier), it ? ItemDisplayName(it) : tr.name);
            dl->PopClipRect();
            dl->AddText(ImVec2(p0.x + w - rs.x - 6.0f * g_scale, p0.y + (rowH - rs.y) * 0.5f),
                        ImGui::ColorConvertFloat4ToU32(kTextDim), right);
            ImGui::PopID();
        }
        ImGui::Dummy(ImVec2(0, 2.0f * g_scale));
        if (PrettyButton(TR("Reset stats"), false, nullptr, 10.0f, 3.5f, 3.0f))
            loot::ResetSessionStats();
        ml::ui::Widgets::SectionCardEnd(g_scale);
    }

    static void DrawCollectionBody(Config& c)
    {
        if (s_gamepadTabDelta != 0)
        {
            CycleSidebarNav(s_gamepadTabDelta);
            s_gamepadTabDelta = 0;
        }
        if (!s_ccInitStyle)
        {
            s_ccInitStyle = true;
            RadarOptions initOpt = MapPins::GetOptions();
            // Default to the detailed list style seen in screenshots 3-14 when first opening
            if (initOpt.listStyle == 0) { /* keep user choice */ }
        }

        static char s_query[96] = "";
        static int  s_onlyMissing = 0; // 0 = all, 1 = missing only (off by default)
        static int  s_onlyNearby  = 0;
        static int  s_sortMode    = 0; // 0 = name, 1 = nearby first, 2 = tier desc

        RadarOptions opt = MapPins::GetOptions();
        bool optChanged = false;

        const loot::Status ls = loot::GetStatus();
        static loot::Nearby s_nearRows[loot::kNearbyRows];
        const int s_nearN = loot::CopyNearby(s_nearRows, loot::kNearbyRows);
        static std::unordered_map<uint32_t, int> s_nearIdxByKey;
        static std::vector<uint32_t> s_nearKeysSorted;
        static uint32_t s_prevNearKeys[loot::kNearbyRows] = {};
        static int      s_prevNearN = -1;
        static float    s_prevNearPx = 0.0f, s_prevNearPz = 0.0f;
        static bool     s_prevNearHasPos = false;
        static uint64_t s_prevNearChkVer = 0;
        static uint64_t s_cachedNearSetStamp = 14695981039346656037ULL;
        const uint64_t nearChkVer = Checklist::Version();
        bool nearDirty = (s_prevNearN != s_nearN || s_prevNearHasPos != ls.hasPos || s_prevNearChkVer != nearChkVer);
        if (!nearDirty && ls.hasPos)
        {
            const float dx = ls.playerX - s_prevNearPx;
            const float dz = ls.playerZ - s_prevNearPz;
            if (dx * dx + dz * dz >= 4.0f) nearDirty = true;
        }
        if (!nearDirty)
        {
            for (int i = 0; i < s_nearN; ++i)
            {
                if (s_nearRows[i].itemKey != s_prevNearKeys[i]) { nearDirty = true; break; }
            }
        }
        if (nearDirty)
        {
            s_nearIdxByKey.clear();
            s_nearKeysSorted.clear();
            for (int i = 0; i < s_nearN; ++i)
            {
                const uint32_t k = s_nearRows[i].itemKey;
                s_prevNearKeys[i] = k;
                if (!k) continue;
                auto it = s_nearIdxByKey.find(k);
                if (it == s_nearIdxByKey.end())
                {
                    s_nearIdxByKey.emplace(k, i);
                    s_nearKeysSorted.push_back(k);
                }
                else if (s_nearRows[i].dist < s_nearRows[it->second].dist)
                {
                    it->second = i;
                }
            }
            std::sort(s_nearKeysSorted.begin(), s_nearKeysSorted.end());
            // Hash ONLY the set of nearby keys (not volatile live distances) so cards never jump around!
            uint64_t stamp = 14695981039346656037ULL;
            for (uint32_t k : s_nearKeysSorted)
            {
                stamp ^= k;
                stamp *= 1099511628211ULL;
            }
            s_cachedNearSetStamp = stamp;
            s_prevNearN = s_nearN;
            s_prevNearPx = ls.playerX;
            s_prevNearPz = ls.playerZ;
            s_prevNearHasPos = ls.hasPos;
            s_prevNearChkVer = nearChkVer;
        }
        const uint64_t nearSetStamp = s_cachedNearSetStamp;
        auto findNearByKey = [&](uint32_t key) -> const loot::Nearby* {
            const auto it = s_nearIdxByKey.find(key);
            return (it != s_nearIdxByKey.end()) ? &s_nearRows[it->second] : nullptr;
        };

        // Sticky pop-in Set / Tier 3+ gear slots (absorbed into Overview "Next missing nearby")
        // so turning the camera never shuffles or hides cards.
        static std::vector<loot::Nearby> s_ovNearSlots;
        static ULONGLONG s_ovNearCheckAt = 0;
        auto findOvSlotByKey = [&](uint32_t key) -> const loot::Nearby* {
            for (const auto& sl : s_ovNearSlots)
                if (sl.itemKey == key) return &sl;
            return nullptr;
        };
        {
            const ULONGLONG nowOv = GetTickCount64();
            if (!ls.started || !ls.actorManager)
            {
                s_ovNearSlots.clear();
            }
            else
            {
                s_ovNearSlots.erase(std::remove_if(s_ovNearSlots.begin(), s_ovNearSlots.end(),
                    [](const loot::Nearby& item) { return item.itemKey && Checklist::IsOwned(item.itemKey); }),
                    s_ovNearSlots.end());
                // Update distance/coords in place if still detected, else recompute live 2D distance from true world player pos
                for (auto& sl : s_ovNearSlots)
                {
                    if (const loot::Nearby* live = findNearByKey(sl.itemKey))
                    {
                        sl = *live;
                    }
                    else if (ls.hasPos)
                    {
                        const float dx = sl.x - ls.playerX;
                        const float dz = sl.z - ls.playerZ;
                        sl.dist = hypotf(dx, dz);
                    }
                }
                if (ls.hasPos)
                {
                    s_ovNearSlots.erase(std::remove_if(s_ovNearSlots.begin(), s_ovNearSlots.end(),
                        [](const loot::Nearby& item) { return item.dist > 1500.0f; }),
                        s_ovNearSlots.end());
                }

                static float s_ovLastX = 0.0f, s_ovLastZ = 0.0f;
                const bool movedFar = ls.hasPos && hypotf(ls.playerX - s_ovLastX, ls.playerZ - s_ovLastZ) > 50.0f;
                if ((s_ovNearSlots.size() < 5 || movedFar) && (s_ovNearSlots.empty() || (nowOv - s_ovNearCheckAt) >= 2500))
                {
                    s_ovNearCheckAt = nowOv;
                    if (ls.hasPos) { s_ovLastX = ls.playerX; s_ovLastZ = ls.playerZ; }
                    if (movedFar) s_ovNearSlots.clear();
                    std::vector<loot::Nearby> cands;
                    auto addCandidate = [&](const loot::Nearby& candidate) {
                        if (!candidate.itemKey || Checklist::IsOwned(candidate.itemKey) || findOvSlotByKey(candidate.itemKey)) return;
                        for (auto& c : cands)
                        {
                            if (c.itemKey != candidate.itemKey) continue;
                            if (candidate.dist < c.dist) c = candidate;
                            return;
                        }
                        cands.push_back(candidate);
                    };
                    for (int i = 0; i < s_nearN; ++i)
                    {
                        const uint32_t k = s_nearRows[i].itemKey;
                        if (!k) continue;
                        const Item* it = ItemDb::Find(k);
                        if (!IsPopInGearItem(it)) continue; // ONLY Sets or Tier 3+ equipment
                        addCandidate(s_nearRows[i]);
                    }
                    // Include known catalog locations as well as live scanner
                    // hits. These are map bearings, so they do not depend on
                    // the much shorter range used for auto-loot detection.
                    if (ls.hasPos)
                    {
                        RadarCache::SpatialIndex& idx = RadarCache::HudCache();
                        idx.EnsureLoaded();
                        RadarCache::StaticQuery sq{};
                        sq.px = ls.playerX;
                        sq.pz = ls.playerZ;
                        sq.radius = 1500.0f;
                        sq.categoryMask = (1u << static_cast<int>(ChecklistCat::Count)) - 1u;
                        sq.rarityMask = 0x3Fu;
                        sq.hideOwned = true;
                        sq.hideOpenedChests = false;
                        sq.acquireOnly = true;
                        const auto& nodes = idx.QueryStatic(sq, Checklist::Version(), OpenedChests::Version());
                        for (const RadarCache::StaticNode& sn : nodes)
                        {
                            const Item* it = ItemDb::Find(sn.key);
                            if (!it || !IsPopInGearItem(it) || findOvSlotByKey(it->key)) continue;
                            const float dist = hypotf(sn.x - ls.playerX, sn.z - ls.playerZ);
                            if (dist > 1500.0f) continue;
                            loot::Nearby candidate{};
                            candidate.dist = dist;
                            candidate.x = sn.x; candidate.y = sn.y; candidate.z = sn.z;
                            candidate.itemKey = it->key;
                            candidate.pinKind = static_cast<int>(PinKind::Collectible);
                            addCandidate(candidate);
                        }
                    }
                    std::stable_sort(cands.begin(), cands.end(), [](const loot::Nearby& a, const loot::Nearby& b) {
                        return a.dist < b.dist;
                    });
                    for (const auto& c : cands)
                    {
                        if (s_ovNearSlots.size() >= 5) break;
                        s_ovNearSlots.push_back(c);
                    }
                }
            }
        }

        static ChecklistStats s_ovCachedStats{};
        static uint64_t s_ovCachedStatsVer = 0;
        const uint64_t ovChkVer = Checklist::Version();
        if (s_ovCachedStatsVer != ovChkVer)
        {
            s_ovCachedStats = Checklist::ComputeStats();
            s_ovCachedStatsVer = ovChkVer;
        }
        const ChecklistStats& stats = s_ovCachedStats;
        const float allPct = stats.total > 0 ? static_cast<float>(stats.owned) / static_cast<float>(stats.total) : 0.0f;

        const float totalW = ImGui::GetContentRegionAvail().x;
        const float sideW  = std::clamp(312.0f * g_scale, 256.0f, totalW * 0.23f);

        // --------------------------------------------------- COL 1: LEFT SIDEBAR ---
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.5f * g_scale, 10.0f * g_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f * g_scale, 3.0f * g_scale));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        if (ImGui::BeginChild("##cc_sidebar", ImVec2(sideW, 0),
                              ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 w0 = ImGui::GetWindowPos();
            const ImVec2 w1(w0.x + ImGui::GetWindowWidth(), w0.y + ImGui::GetWindowHeight());
            // Dark obsidian stone background (#11141B)
            dl->AddRectFilled(w0, w1, IM_COL32(17, 20, 27, 255));
            ml::ui::Widgets::DrawTexturedObsidianTiled(dl, w0, w1, IM_COL32(216, 224, 240, 255), g_scale);
            dl->AddRectFilled(w0, w1, IM_COL32(17, 20, 27, 68));

            auto sideNavRow = [&](const char* id, const char* label, const char* rightTxt, bool active, float frac, ChecklistCat iconCat, bool showBar) {
                ImGui::PushID(id);
                const float h = showBar ? 35.0f * g_scale : 32.0f * g_scale;
                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const ImVec2 p1(p0.x + ImGui::GetContentRegionAvail().x, p0.y + h);
                const bool clicked = ImGui::InvisibleButton("##sbtn", ImVec2(p1.x - p0.x, h));
                const bool hov = ImGui::IsItemHovered();
                if (active)
                {
                    ml::ui::Widgets::DrawSidebarActivePlate(dl, p0, p1, g_scale);
                }
                else if (hov)
                {
                    dl->AddRectFilledMultiColor(p0, p1,
                                                ImGui::ColorConvertFloat4ToU32(ImVec4(kGold.x, kGold.y, kGold.z, 0.10f)),
                                                ImGui::ColorConvertFloat4ToU32(ImVec4(kGold.x, kGold.y, kGold.z, 0.02f)),
                                                ImGui::ColorConvertFloat4ToU32(ImVec4(kGold.x, kGold.y, kGold.z, 0.02f)),
                                                ImGui::ColorConvertFloat4ToU32(ImVec4(kGold.x, kGold.y, kGold.z, 0.08f)));
                    dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(kGoldDim.x, kGoldDim.y, kGoldDim.z, 0.28f)), 0.0f, 0, std::max(0.8f, 1.0f * g_scale));
                }

                const ImVec2 ic(p0.x + 21.0f * g_scale, p0.y + h * 0.5f);
                if (active)
                {
                    dl->AddCircleFilled(ic, 11.2f * g_scale, ImGui::ColorConvertFloat4ToU32(ImVec4(kCrimson.x * 0.65f, kCrimson.y * 0.65f, kCrimson.z * 0.65f, 0.96f)), 24);
                    dl->AddCircle(ic, 11.8f * g_scale, ImGui::ColorConvertFloat4ToU32(kGold), 24, std::max(1.0f, 1.25f * g_scale));
                    dl->AddCircle(ic, 9.4f * g_scale,  ImGui::ColorConvertFloat4ToU32(ImVec4(kGoldDim.x, kGoldDim.y, kGoldDim.z, 0.90f)), 24, std::max(0.8f, 1.0f * g_scale));
                    DrawCategoryEmblem(dl, ic, 6.6f * g_scale, iconCat, ImGui::ColorConvertFloat4ToU32(ImVec4(kGold.x * 0.6f + 0.4f, kGold.y * 0.6f + 0.4f, kGold.z * 0.6f + 0.4f, 1.0f)));
                }
                else
                {
                    dl->AddCircleFilled(ic, 10.6f * g_scale, IM_COL32(19, 21, 28, 240), 22);
                    dl->AddCircle(ic, 10.6f * g_scale,
                                  hov ? ImGui::ColorConvertFloat4ToU32(ImVec4(kGold.x, kGold.y, kGold.z, 0.85f)) : ImGui::ColorConvertFloat4ToU32(ImVec4(kGoldDim.x, kGoldDim.y, kGoldDim.z, 0.68f)),
                                  22, std::max(0.9f, 1.1f * g_scale));
                    DrawCategoryEmblem(dl, ic, 6.6f * g_scale, iconCat,
                                       hov ? ImGui::ColorConvertFloat4ToU32(kGold) : ImGui::ColorConvertFloat4ToU32(ImVec4(kGoldDim.x, kGoldDim.y, kGoldDim.z, 0.88f)));
                }

                ImFont* sf = g_fontSub ? g_fontSub : ImGui::GetFont();
                const float sfSz = g_fontSub ? g_fontSub->FontSize : ImGui::GetFontSize();
                const ImVec2 lsSz = sf->CalcTextSizeA(sfSz, FLT_MAX, 0.0f, label);
                const ImVec2 rs = (rightTxt && rightTxt[0]) ? ImGui::CalcTextSize(rightTxt) : ImVec2(0, 0);
                const float sfY = p0.y + (h - lsSz.y) * 0.5f;
                const ImU32 lblCol = active
                    ? IM_COL32(242, 228, 196, 255)
                    : (hov ? IM_COL32(238, 222, 186, 255) : IM_COL32(208, 196, 172, 235));

                float lblMaxX = p1.x - (rightTxt && rightTxt[0] ? (rs.x + 14.0f * g_scale) : (10.0f * g_scale));
                if (showBar)
                {
                    const float rightPad = 8.0f * g_scale;
                    const float pctSlotW = std::max(rs.x, ImGui::CalcTextSize("100 %").x) + 6.0f * g_scale;
                    const float bx1 = p1.x - rightPad - pctSlotW - 7.0f * g_scale;
                    const float bx0 = bx1 - 34.0f * g_scale;
                    const float by0 = p0.y + (h - 3.0f * g_scale) * 0.5f;
                    const float by1 = by0 + 3.0f * g_scale;
                    lblMaxX = bx0 - 8.0f * g_scale;
                    ml::ui::Widgets::DrawSidebarDiamondProgressBar(dl, ImVec2(bx0, by0), ImVec2(bx1, by1), frac, g_scale);
                }

                const float lblStartX = p0.x + 40.0f * g_scale;
                const float maxLblW = std::max(24.0f * g_scale, lblMaxX - lblStartX);
                char fittedLbl[128];
                bool lblTruncated = false;
                FitCardLabelBuf(sf, sfSz, label, maxLblW, fittedLbl, sizeof fittedLbl, &lblTruncated);
                dl->PushClipRect(ImVec2(p0.x + 38.0f * g_scale, p0.y), ImVec2(std::max(p0.x + 42.0f * g_scale, lblMaxX), p1.y), true);
                dl->AddText(sf, sfSz, ImVec2(lblStartX + 1.0f, sfY + 1.0f), IM_COL32(6, 7, 10, 200), fittedLbl);
                dl->AddText(sf, sfSz, ImVec2(lblStartX, sfY), lblCol, fittedLbl);
                dl->PopClipRect();
                if (hov && lblTruncated)
                    ImGui::SetTooltip("%s", label);
                if (rightTxt && rightTxt[0])
                {
                    const float rx = p1.x - rs.x - 8.0f * g_scale;
                    const float ry = p0.y + (h - rs.y) * 0.5f;
                    if (active && showBar)
                    {
                        const ImVec2 bMin(rx - 5.0f * g_scale, ry - 2.0f * g_scale);
                        const ImVec2 bMax(p1.x - 4.0f * g_scale, ry + rs.y + 2.0f * g_scale);
                        dl->AddRectFilled(bMin, bMax, IM_COL32(14, 16, 22, 235), 2.0f * g_scale);
                        dl->AddRect(bMin, bMax, IM_COL32(138, 109, 59, 220), 2.0f * g_scale, 0, std::max(0.8f, 1.0f * g_scale));
                    }
                    const ImU32 rightCol = active
                        ? IM_COL32(238, 220, 178, 255)
                        : (hov ? IM_COL32(230, 210, 168, 255)
                               : (showBar ? IM_COL32(198, 186, 164, 235) : IM_COL32(154, 161, 172, 230)));
                    dl->AddText(ImVec2(rx, ry), rightCol, rightTxt);
                }
                ImGui::PopID();
                return clicked;
            };

            auto sidebarSection = [&](const char* title) {
                ImGui::Dummy(ImVec2(0, 4.0f * g_scale));
                const char* trTitle = TR(title);
                ImFont* hf = g_fontHead ? g_fontHead : g_fontBody;
                const float hfSz = hf ? hf->FontSize : ImGui::GetFontSize();
                const ImVec2 tsz = hf ? hf->CalcTextSizeA(hfSz, FLT_MAX, 0.0f, trTitle) : ImGui::CalcTextSize(trTitle);
                const float availW = ImGui::GetContentRegionAvail().x;
                const ImVec2 sp = ImGui::GetCursorScreenPos();
                const float cx = sp.x + availW * 0.5f;
                dl->AddText(hf, hfSz, ImVec2(cx - tsz.x * 0.5f + 1.0f * g_scale, sp.y + 1.0f * g_scale),
                            IM_COL32(6, 7, 10, 195), trTitle);
                dl->AddText(hf, hfSz, ImVec2(cx - tsz.x * 0.5f, sp.y),
                            IM_COL32(216, 200, 168, 255), trTitle); // #D8C8A8
                const float divY = sp.y + tsz.y + 6.0f * g_scale;
                ml::ui::Widgets::DrawSidebarDiamondDivider(dl, ImVec2(cx, divY), std::max(20.0f * g_scale, availW * 0.46f), g_scale);
                ImGui::Dummy(ImVec2(availW, tsz.y + 13.0f * g_scale));
            };

            char ownedBuf[24];
            snprintf(ownedBuf, sizeof ownedBuf, "%d", stats.owned);

            static float s_sidebarFooterH = 0.0f;
            static float s_sidebarFooterScale = 0.0f;
            if (std::fabs(s_sidebarFooterScale - g_scale) > 0.001f)
            {
                s_sidebarFooterH = 0.0f;
                s_sidebarFooterScale = g_scale;
            }
            const float footerReserve = (s_sidebarFooterH > 0.0f) ? s_sidebarFooterH : 330.0f * g_scale;
            const float availSideY = ImGui::GetContentRegionAvail().y;
            const float scrollH = std::max(40.0f * g_scale, availSideY - footerReserve - ImGui::GetStyle().ItemSpacing.y);

            if (ImGui::BeginChild("##cc_sidebar_scroll", ImVec2(0, scrollH), ImGuiChildFlags_None))
            {
                dl = ImGui::GetWindowDrawList();
                const ImVec2 scWinPos = ImGui::GetWindowPos();
                const ImVec2 scWinMax(scWinPos.x + ImGui::GetWindowWidth(), scWinPos.y + ImGui::GetWindowHeight());
                dl->PushClipRect(scWinPos, scWinMax, true);

                if (sideNavRow("ov", TR("Overview"), "", s_ccNav == CcNavMode::Overview, allPct, ChecklistCat::Abyss, false))
                    s_ccNav = CcNavMode::Overview;

                if (sideNavRow("my", TR("My collection"), ownedBuf, s_ccNav == CcNavMode::MyCollection, allPct, ChecklistCat::Housing, false))
                    s_ccNav = CcNavMode::MyCollection;

                sidebarSection("TO FIND");

                static uint64_t s_sideStatsVer = UINT64_MAX;
                static int      s_sideSetsOwn = 0, s_sideSetsTot = 0;
                static int      s_sideMountsOwn = 0, s_sideMountsTot = 0;
                static int      s_sidePetsOwn = 0, s_sidePetsTot = 0;
                static int      s_sideCraftOwn = 0, s_sideCraftTot = 0;
                const uint64_t sideCurVer = Checklist::Version();
                if (s_sideStatsVer != sideCurVer)
                {
                    s_sideStatsVer = sideCurVer;
                    s_sideSetsOwn = 0;
                    const auto& sets = Checklist::ItemSets();
                    s_sideSetsTot = static_cast<int>(sets.size());
                    for (const auto& set : sets)
                    {
                        int own = 0;
                        for (uint32_t key : set.itemKeys) if (Checklist::IsOwned(key)) ++own;
                        if (!set.itemKeys.empty() && own == static_cast<int>(set.itemKeys.size())) ++s_sideSetsOwn;
                    }
                    const MountPetCounts mp = CachedMountPetCounts();
                    s_sideMountsTot = mp.mountsTot;
                    s_sideMountsOwn = mp.mountsOwn;
                    s_sidePetsTot   = mp.petsTot;
                    s_sidePetsOwn   = mp.petsOwn;
                    Recipes::GearCraftStats(&s_sideCraftOwn, &s_sideCraftTot);
                }

                for (int ci = 0; ci < static_cast<int>(ChecklistCat::Count); ++ci)
                {
                const ChecklistCat cat = static_cast<ChecklistCat>(ci);
                char pctBuf[24], idBuf[16];
                int ct = stats.catTotal[ci], co = stats.catOwned[ci];
                if (cat == ChecklistCat::MountsPets)
                {
                    ct += s_sideMountsTot + s_sidePetsTot;
                    co += s_sideMountsOwn + s_sidePetsOwn;
                }
                const float cf = ct > 0 ? static_cast<float>(co) / static_cast<float>(ct) : 0.0f;
                snprintf(pctBuf, sizeof pctBuf, "%.0f %%", cf * 100.0f);
                snprintf(idBuf, sizeof idBuf, "cat%d", ci);
                static bool s_ccCatExpanded = true;
                const bool catActive = (s_ccNav == CcNavMode::Category && s_ccCat == ci);
                if (sideNavRow(idBuf, TR(Checklist::CategoryName(cat)), pctBuf, catActive, cf, cat, true))
                {
                    if (catActive)
                    {
                        s_ccCatExpanded = !s_ccCatExpanded;
                    }
                    else
                    {
                        s_ccNav = CcNavMode::Category;
                        s_ccCat = ci;
                        s_ccSub = -1;
                        s_ccCatExpanded = true;
                    }
                }

                // Expand the active sidebar category into the same subcategories
                // shown below the search field. The catch-all option is omitted.
                if (s_ccNav == CcNavMode::Category && s_ccCat == ci && s_ccCatExpanded)
                {
                    int subCounts[8] = {}, subOwnedCounts[8] = {};
                    const int count = Checklist::SubCategoryCount(cat);
                    Checklist::ComputeSubStats(cat, subCounts, subOwnedCounts);
                    ImGui::Indent(33.0f * g_scale);
                    auto sideSubRow = [&](const char* uid, const char* label, const char* countText, bool selected, int subValue) {
                        ImGui::PushID(uid);
                        const float rowH = 29.0f * g_scale;
                        const ImVec2 p0 = ImGui::GetCursorScreenPos();
                        const float rowW = ImGui::GetContentRegionAvail().x;
                        const ImVec2 p1(p0.x + rowW, p0.y + rowH);
                        const bool clicked = ImGui::InvisibleButton("##side_sub", ImVec2(rowW, rowH));
                        const bool hovered = ImGui::IsItemHovered();
                        if (selected)
                        {
                            dl->AddRectFilledMultiColor(p0, p1,
                                                        ImGui::ColorConvertFloat4ToU32(ImVec4(kCrimson.x * 0.65f, kCrimson.y * 0.65f, kCrimson.z * 0.65f, 0.72f)),
                                                        ImGui::ColorConvertFloat4ToU32(ImVec4(kCrimson.x * 0.25f, kCrimson.y * 0.25f, kCrimson.z * 0.25f, 0.45f)),
                                                        ImGui::ColorConvertFloat4ToU32(ImVec4(kCrimson.x * 0.25f, kCrimson.y * 0.25f, kCrimson.z * 0.25f, 0.45f)),
                                                        ImGui::ColorConvertFloat4ToU32(ImVec4(kCrimson.x * 0.65f, kCrimson.y * 0.65f, kCrimson.z * 0.65f, 0.72f)));
                            dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(kGoldDim.x, kGoldDim.y, kGoldDim.z, 0.55f)), 0.0f, 0, std::max(0.8f, 1.0f * g_scale));
                        }
                        else if (hovered)
                        {
                            dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(kGold.x, kGold.y, kGold.z, 0.08f)), 2.0f * g_scale);
                        }
                        dl->AddRectFilled(ImVec2(p0.x + 2.0f * g_scale, p0.y + 6.0f * g_scale),
                                          ImVec2(p0.x + 3.5f * g_scale, p1.y - 6.0f * g_scale),
                                          selected ? ImGui::ColorConvertFloat4ToU32(kGold) : ImGui::ColorConvertFloat4ToU32(ImVec4(kGoldDim.x, kGoldDim.y, kGoldDim.z, 0.55f)), 0.8f * g_scale);
                        const ImU32 textCol = (selected || hovered)
                            ? IM_COL32(242, 228, 196, 255)
                            : IM_COL32(196, 192, 184, 225);
                        const float lblX = p0.x + 12.0f * g_scale;
                        const ImVec2 cntSz = (countText && countText[0]) ? ImGui::CalcTextSize(countText) : ImVec2(0, 0);
                        const float lblMaxX = p1.x - ((countText && countText[0]) ? (cntSz.x + 14.0f * g_scale) : (8.0f * g_scale));
                        const float maxLblW = std::max(20.0f * g_scale, lblMaxX - lblX);
                        char fittedLbl[128];
                        bool lblTruncated = false;
                        FitCardLabelBuf(ImGui::GetFont(), ImGui::GetFontSize(), label, maxLblW, fittedLbl, sizeof fittedLbl, &lblTruncated);
                        dl->PushClipRect(ImVec2(lblX, p0.y), ImVec2(std::max(lblX + 20.0f * g_scale, lblMaxX), p1.y), true);
                        dl->AddText(ImVec2(lblX, p0.y + (rowH - ImGui::GetTextLineHeight()) * 0.5f), textCol, fittedLbl);
                        dl->PopClipRect();
                        if (hovered && lblTruncated)
                            ImGui::SetTooltip("%s", label);
                        if (countText && countText[0])
                        {
                            dl->AddText(ImVec2(p1.x - cntSz.x - 8.0f * g_scale, p0.y + (rowH - cntSz.y) * 0.5f),
                                        selected ? IM_COL32(223, 196, 140, 255) : IM_COL32(154, 161, 172, 235), countText); // #9AA1AC
                        }
                        ImGui::PopID();
                        if (clicked)
                        {
                            s_ccNav = CcNavMode::Category;
                            s_ccCat = ci;
                            s_ccSub = subValue;
                        }
                    };

                    if (cat == ChecklistCat::Gear)
                    {
                        char countText[24];
                        snprintf(countText, sizeof countText, "%d/%d", s_sideSetsOwn, s_sideSetsTot);
                        sideSubRow("sets", TR("Sets"), countText, s_ccSub == -2, -2);
                    }
                    for (int sub = 0; sub < count; ++sub)
                    {
                        if (cat == ChecklistCat::Gear && sub == 4) continue;
                        int total = subCounts[sub], owned = subOwnedCounts[sub];
                        if (cat == ChecklistCat::MountsPets && sub == 0)
                        {
                            total = s_sideMountsTot;
                            owned = s_sideMountsOwn;
                        }
                        else if (cat == ChecklistCat::MountsPets && sub == 1)
                        {
                            total = s_sidePetsTot;
                            owned = s_sidePetsOwn;
                        }
                        char countText[24], uid[20];
                        snprintf(countText, sizeof countText, "%d/%d", owned, total);
                        snprintf(uid, sizeof uid, "sub-%d", sub);
                        sideSubRow(uid, TR(Checklist::SubCategoryName(cat, sub)), countText, s_ccSub == sub, sub);
                    }
                    if (cat == ChecklistCat::Gear)
                    {
                        char countText[24];
                        snprintf(countText, sizeof countText, "%d/%d", s_sideCraftOwn, s_sideCraftTot);
                        sideSubRow("craft", TR("Craft"), countText, s_ccSub == -3, -3);

                        snprintf(countText, sizeof countText, "%d/%d", subOwnedCounts[4], subCounts[4]);
                        sideSubRow("sub-4", TR(Checklist::SubCategoryName(cat, 4)), countText, s_ccSub == 4, 4);
                    }
                    ImGui::Unindent(33.0f * g_scale);
                }
            }
                dl->PopClipRect();
            }
            ImGui::EndChild();

            dl = ImGui::GetWindowDrawList();
            const float footerStartY = ImGui::GetCursorPosY();
            // The continuous obsidian stone background drawn at (w0, w1) spans behind both
            // the clipped scroll area above and this fixed JOURNAL footer.
            sidebarSection("JOURNAL");
            if (sideNavRow("hist", TR("History"), ownedBuf, s_ccNav == CcNavMode::History, 1.0f, ChecklistCat::Lore, false))
                s_ccNav = CcNavMode::History;
            if (sideNavRow("bags", TR("My Bag & Storages"), "", s_ccNav == CcNavMode::BagStorage, 1.0f, ChecklistCat::Keys, false))
                s_ccNav = CcNavMode::BagStorage;
            if (sideNavRow("best", TR("Drop Bestiary"), "", s_ccNav == CcNavMode::Bestiary, 1.0f, ChecklistCat::Abyss, false))
            {
                s_ccNav = CcNavMode::Bestiary;
                s_ccSelKey = 0;
                s_ccSelSetKey.clear();
            }
            char wishBuf[24];
            EnsureWishlistLoaded();
            snprintf(wishBuf, sizeof wishBuf, "%d", static_cast<int>(s_wishlistGoals.size()));
            if (sideNavRow("wish", TR("Goals"), wishBuf, s_ccNav == CcNavMode::Wishlist, 1.0f, ChecklistCat::Gear, false))
            {
                s_ccNav = CcNavMode::Wishlist;
                s_ccSelKey = 0;
                s_ccSelSetKey.clear();
            }
            if (sideNavRow("mapv", TR("Map"), "", s_ccNav == CcNavMode::MapView, 1.0f, ChecklistCat::Lore, false))
                s_ccNav = CcNavMode::MapView;
            if (sideNavRow("cprof", TR("Profitable Craft"), "", s_ccNav == CcNavMode::CraftProfit, 1.0f, ChecklistCat::Gear, false))
                s_ccNav = CcNavMode::CraftProfit;
            {
                char bondsBuf[24];
                const int bRec = Bonds::RecruitedActionableCount();
                const int bTot = Bonds::ActionableTotalCount();
                snprintf(bondsBuf, sizeof bondsBuf, "%d/%d", bRec, bTot);
                const float bPct = (bTot > 0) ? (static_cast<float>(bRec) / static_cast<float>(bTot)) : 0.0f;
                if (sideNavRow("bonds", TR("Bonds"), bondsBuf, s_ccNav == CcNavMode::Bonds, bPct, ChecklistCat::Housing, false))
                    s_ccNav = CcNavMode::Bonds;
            }

            {
                const float availW = ImGui::GetContentRegionAvail().x;
                const ImVec2 sp = ImGui::GetCursorScreenPos();
                const float divY = sp.y + 6.0f * g_scale;
                ml::ui::Widgets::DrawSidebarDiamondDivider(dl, ImVec2(sp.x + availW * 0.5f, divY), std::max(20.0f * g_scale, availW * 0.46f), g_scale);
                ImGui::Dummy(ImVec2(availW, 13.0f * g_scale));
            }
            if (sideNavRow("cfgv", TR("Settings"), "", s_ccNav == CcNavMode::SettingsView, 1.0f, ChecklistCat::AbyssGear, false))
                s_ccNav = CcNavMode::SettingsView;
            {
                char verBuf[48];
                snprintf(verBuf, sizeof verBuf, "CrimsonQoL v%s", ML_VERSION_FULL);
                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                const float availW = ImGui::GetContentRegionAvail().x;
                const float tw = ImGui::CalcTextSize(verBuf).x;
                ImGui::Dummy(ImVec2(0.0f, 3.0f * g_scale));
                if (availW > tw) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (availW - tw) * 0.5f);
                ImGui::TextColored(ml::ui::Tokens::kMutedText, "%s", verBuf);
                if (g_fontSmall) ImGui::PopFont();
            }
            s_sidebarFooterH = ImGui::GetCursorPosY() - footerStartY;

            // Double aged-gold inner border around the sidebar (and dividing right edge), never invading the top header
            const float tOut = std::max(1.0f, 1.5f * g_scale);
            const float tGrv = std::max(1.0f, 1.5f * g_scale);
            const float tIn  = std::max(0.8f, 1.0f * g_scale);
            const float offOut = tOut * 0.5f;
            const float offGrv = tOut + tGrv * 0.5f;
            const float offIn  = tOut + tGrv + tIn * 0.5f;
            dl->AddRect(ImVec2(w0.x + offOut, w0.y + offOut), ImVec2(w1.x - offOut, w1.y - offOut),
                        IM_COL32(184, 150, 90, 240), 0.0f, 0, tOut); // #B8965A
            dl->AddRect(ImVec2(w0.x + offGrv, w0.y + offGrv), ImVec2(w1.x - offGrv, w1.y - offGrv),
                        IM_COL32(9, 10, 13, 245), 0.0f, 0, tGrv);    // #090A0D
            dl->AddRect(ImVec2(w0.x + offIn, w0.y + offIn), ImVec2(w1.x - offIn, w1.y - offIn),
                        IM_COL32(94, 72, 35, 225), 0.0f, 0, tIn);    // #5E4823
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);

        // Recompute active category & Master-Detail (~60% / ~40%) pane widths AFTER sidebar input so clicks take effect on the exact same frame.
        const ChecklistCat curCat = static_cast<ChecklistCat>(std::clamp(s_ccCat, 0, static_cast<int>(ChecklistCat::Count) - 1));
        const int subCount = Checklist::SubCategoryCount(curCat);
        int subTotal[8] = {}, subOwned[8] = {};
        if (s_ccNav == CcNavMode::Category)
            Checklist::ComputeSubStats(curCat, subTotal, subOwned);
        const bool hasItemDetails = (!s_ccSelSetKey.empty() && Checklist::FindSet(s_ccSelSetKey) != nullptr) ||
                                    (s_ccSelKey != 0 && (
                                        (IsSynthMountKey(s_ccSelKey) && Checklist::FindMount(s_ccSelKey) != nullptr) ||
                                        (IsSynthPetKey(s_ccSelKey) && Checklist::FindPet(s_ccSelKey) != nullptr) ||
                                        (!IsSynthMountKey(s_ccSelKey) && !IsSynthPetKey(s_ccSelKey) && ItemDb::Find(s_ccSelKey) != nullptr)));
        const bool showRight = (s_ccNav != CcNavMode::SettingsView && s_ccNav != CcNavMode::MapView && s_ccNav != CcNavMode::Bonds && hasItemDetails);
        const float workW   = std::max(400.0f, totalW - sideW - ImGui::GetStyle().ItemSpacing.x * (showRight ? 2.0f : 1.0f));
        const float rightW  = showRight ? std::clamp(workW * 0.38f, 320.0f * g_scale, 500.0f * g_scale) : 0.0f;
        const float centerW = std::max(340.0f, workW - rightW);

        // --------------------------------------------------- COL 2: CENTER AREA ---
        ImGui::SameLine();
        if (ImGui::BeginChild("##cc_center", ImVec2(centerW, 0), ImGuiChildFlags_Borders))
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 w0 = ImGui::GetWindowPos();
            const ImVec2 w1(w0.x + ImGui::GetWindowWidth(), w0.y + ImGui::GetWindowHeight());
            DrawBackdropGlow(dl, w0, w1);
            ImGui::PushTextWrapPos(0.0f);

            if (s_ccNav == CcNavMode::SettingsView)
            {
                DrawSettingsArea(c);
            }
            else if (s_ccNav == CcNavMode::MapView)
            {
                TabMap();
            }
            else if (s_ccNav == CcNavMode::CraftProfit)
            {
                DrawCraftProfitView();
            }
            else if (s_ccNav == CcNavMode::Bonds)
            {
                DrawBondsTab(g_scale, g_fontHead, g_fontSmall);
            }
            else if (s_ccNav == CcNavMode::Bestiary)
            {
                Section(TR("Drop Bestiary"));
                static char s_bestQuery[64] = "";
                static bool s_bestOnlyMissing = false;
                static int  s_selBestIdx = 0;

                const auto& bestDb = GetBestiaryDb();
                const bool hasBestJump = !s_bestJumpEnemy.empty();
                if (hasBestJump)
                {
                    snprintf(s_bestQuery, sizeof s_bestQuery, "%s", s_bestJumpEnemy.c_str());
                    s_bestOnlyMissing = false;
                }
                ml::ui::Widgets::SearchInput("##best_search", TR("Search boss, enemy or drop item..."),
                                             s_bestQuery, sizeof s_bestQuery, ImGui::GetContentRegionAvail().x, g_scale, false);
                if (ml::ui::Widgets::FilterChip(TR("Only missing drops"), s_bestOnlyMissing, ImGui::ColorConvertFloat4ToU32(kGold), g_scale, 10.0f, 4.0f))
                    s_bestOnlyMissing = !s_bestOnlyMissing;
                ml::ui::Widgets::GradientDivider(g_scale, 3.0f);

                struct BestRow { int idx; int owned; int total; };
                static std::vector<BestRow> s_bestRows;
                static std::string          s_lastBestQuery;
                static bool                 s_lastBestOnlyMissing = false;
                static uint64_t             s_lastBestChkVer = UINT64_MAX;

                const uint64_t bestChkVer = Checklist::Version();
                if (hasBestJump || s_lastBestQuery != s_bestQuery || s_lastBestOnlyMissing != s_bestOnlyMissing || s_lastBestChkVer != bestChkVer)
                {
                    const std::string bq = Lower(s_bestQuery);
                    s_bestRows.clear();
                    s_bestRows.reserve(bestDb.size());
                    for (int ei = 0; ei < static_cast<int>(bestDb.size()); ++ei)
                    {
                        const auto& e = bestDb[ei];
                        int ownCnt = 0;
                        bool qMatch = bq.empty() || (e.loName.find(bq) != std::string::npos);
                        for (const auto& d : e.drops)
                        {
                            if (Checklist::IsOwned(d.itemKey)) ++ownCnt;
                            if (!qMatch)
                            {
                                if (const Item* di = ItemDb::Find(d.itemKey))
                                {
                                    if (Contains(di->name, bq) || Contains(Checklist::PtBrName(d.itemKey), bq))
                                        qMatch = true;
                                }
                            }
                        }
                        if (!qMatch) continue;
                        const int tot = static_cast<int>(e.drops.size());
                        if (s_bestOnlyMissing && ownCnt >= tot) continue;
                        s_bestRows.push_back({ ei, ownCnt, tot });
                    }
                    s_lastBestQuery = s_bestQuery;
                    s_lastBestOnlyMissing = s_bestOnlyMissing;
                    s_lastBestChkVer = bestChkVer;
                }

                if (hasBestJump)
                {
                    const std::string target = Lower(s_bestJumpEnemy.c_str());
                    for (int ri = 0; ri < static_cast<int>(s_bestRows.size()); ++ri)
                    {
                        if (bestDb[s_bestRows[ri].idx].loName == target)
                        {
                            s_selBestIdx = ri;
                            break;
                        }
                    }
                    s_bestJumpEnemy.clear();
                }

                if (s_bestRows.empty())
                {
                    ml::ui::Widgets::DrawEmptyState(TR("Drop Bestiary"), TR("No matching enemies or bosses found."), g_fontSub, g_scale, 130.0f);
                }
                else
                {
                    if (s_selBestIdx < 0 || s_selBestIdx >= static_cast<int>(s_bestRows.size()))
                        s_selBestIdx = 0;
                    const float availH = std::max(200.0f, ImGui::GetContentRegionAvail().y);
                    const float topH = std::max(140.0f, availH * 0.44f);
                    ImGui::TextDisabled(TR("%d enemies / bosses"), static_cast<int>(s_bestRows.size()));
                    if (ImGui::BeginChild("##best_enemies", ImVec2(0, topH), ImGuiChildFlags_Borders))
                    {
                        ImDrawList* edl = ImGui::GetWindowDrawList();
                        const float eCardH = 38.0f * g_scale;
                        const float eGap   = 4.0f * g_scale;
                        const float erowH  = eCardH + eGap;
                        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, eGap));
                        ImGuiListClipper eclip;
                        eclip.Begin(static_cast<int>(s_bestRows.size()), erowH);
                        while (eclip.Step())
                        {
                            for (int ri = eclip.DisplayStart; ri < eclip.DisplayEnd; ++ri)
                            {
                                const BestRow& br = s_bestRows[ri];
                                const BestiaryEntry& be = bestDb[br.idx];
                                const bool sel = (s_selBestIdx == ri);
                                ImGui::PushID(br.idx + 81000);
                                const ImVec2 ep0 = ImGui::GetCursorScreenPos();
                                const ImVec2 ep1(ep0.x + ImGui::GetContentRegionAvail().x, ep0.y + eCardH);
                                if (ImGui::InvisibleButton("##b_en", ImVec2(ep1.x - ep0.x, eCardH)))
                                    s_selBestIdx = ri;
                                const bool hov = ImGui::IsItemHovered();
                                edl->AddRectFilled(ep0, ep1, IM_COL32(14, 16, 21, 242), 3.5f * g_scale);
                                ml::ui::Widgets::DrawTexturedObsidianPanorama(edl, ImVec2(ep0.x + 1.0f, ep0.y + 1.0f), ImVec2(ep1.x - 1.0f, ep1.y - 1.0f),
                                                                              br.idx + 300, IM_COL32(232, 236, 244, 214), g_scale);
                                if (sel)
                                    edl->AddRectFilled(ep0, ep1, ImGui::ColorConvertFloat4ToU32(ImVec4(kCrimson.x, kCrimson.y, kCrimson.z, 0.42f)), 3.5f * g_scale);
                                else if (hov)
                                    edl->AddRectFilled(ep0, ep1, ImGui::ColorConvertFloat4ToU32(ImVec4(kGold.x, kGold.y, kGold.z, 0.09f)), 3.5f * g_scale);
                                edl->AddRect(ep0, ep1, sel ? ImGui::ColorConvertFloat4ToU32(kGold) : ImGui::ColorConvertFloat4ToU32(hov ? ml::ui::Tokens::kHairlineHi : ml::ui::Tokens::kHairline), 3.5f * g_scale, 0, sel ? 1.4f * g_scale : 1.0f * g_scale);
                                char cntStr[32];
                                snprintf(cntStr, sizeof cntStr, "%d / %d", br.owned, br.total);
                                const ImVec2 csz = ImGui::CalcTextSize(cntStr);
                                edl->PushClipRect(ImVec2(ep0.x + 10 * g_scale, ep0.y), ImVec2(std::max(ep0.x + 40.0f, ep1.x - csz.x - 14 * g_scale), ep1.y), true);
                                edl->AddText(ImVec2(ep0.x + 12 * g_scale, ep0.y + (eCardH - ImGui::GetTextLineHeight()) * 0.5f),
                                             ImGui::ColorConvertFloat4ToU32(sel ? kGold : kText), be.name.c_str());
                                edl->PopClipRect();
                                edl->AddText(ImVec2(ep1.x - csz.x - 12 * g_scale, ep0.y + (eCardH - csz.y) * 0.5f),
                                             ImGui::ColorConvertFloat4ToU32(sel ? kText : (br.owned >= br.total ? kGood : kGoldDim)), cntStr);
                                ImGui::PopID();
                            }
                        }
                        ImGui::PopStyleVar();
                    }
                    ImGui::EndChild();

                    const BestiaryEntry& selBe = bestDb[s_bestRows[s_selBestIdx].idx];
                    ImGui::TextColored(kGold, TR("Loot sources from %s (%d):"), selBe.name.c_str(), static_cast<int>(selBe.drops.size()));
                    if (ImGui::BeginChild("##best_drops", ImVec2(0, 0), ImGuiChildFlags_None))
                    {
                        ImDrawList* ddl = ImGui::GetWindowDrawList();
                        Recipes::BuildIndex();
                        const float dCardH = 48.0f * g_scale;
                        const float dGap   = 4.0f * g_scale;
                        const float drowH  = dCardH + dGap;
                        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, dGap));
                        ImGuiListClipper dclip;
                        dclip.Begin(static_cast<int>(selBe.drops.size()), drowH);
                        while (dclip.Step())
                        {
                            for (int di = dclip.DisplayStart; di < dclip.DisplayEnd; ++di)
                            {
                                const BestiaryDrop& bd = selBe.drops[di];
                                const Item* dit = ItemDb::Find(bd.itemKey);
                                if (!dit) { ImGui::Dummy(ImVec2(0, dCardH)); continue; }
                                const bool owned = Checklist::IsOwned(bd.itemKey);
                                const bool spoil = (opt.noSpoilers && !owned);
                                const bool selD = (s_ccSelKey == bd.itemKey);
                                const bool isTrk = (Checklist::TrackedKey() == bd.itemKey);
                                const loot::Nearby* nearHit = findNearByKey(bd.itemKey);
                                Checklist::ItemCoord icDrp{};
                                const bool hasNav = !spoil && (nearHit != nullptr || Checklist::CoordsOf(bd.itemKey, &icDrp));

                                ImGui::PushID(static_cast<int>(bd.itemKey) + 84000 + di);
                                const ImVec2 dp0 = ImGui::GetCursorScreenPos();
                                const float rowFullW = ImGui::GetContentRegionAvail().x;
                                const ImVec2 dp1(dp0.x + rowFullW, dp0.y + dCardH);
                                const float midY = (dp0.y + dp1.y) * 0.5f;
                                const ImVec2 bc(dp1.x - 18.0f * g_scale, midY);
                                const bool inBadge = ImGui::IsMouseHoveringRect(ImVec2(bc.x - 14.0f * g_scale, bc.y - 14.0f * g_scale),
                                                                                ImVec2(bc.x + 14.0f * g_scale, bc.y + 14.0f * g_scale));

                                const char* actLbl = (hasNav || isTrk) ? TR("Guide") : TR("Goals");
                                const ImVec2 actTs = ImGui::CalcTextSize(actLbl);
                                const float actPillW = !spoil ? (actTs.x + 22.0f * g_scale) : 0.0f;
                                const float actPillH = 24.0f * g_scale;
                                const float checkReserveW = 34.0f * g_scale;
                                const float actZoneW = !spoil ? (actPillW + 6.0f * g_scale) : 0.0f;
                                const float mainClickW = std::max(60.0f, rowFullW - checkReserveW - actZoneW);

                                if (ImGui::InvisibleButton("##b_drp", ImVec2(mainClickW, dCardH)))
                                {
                                    if (ImGui::GetIO().KeyShift && s_ccSelKey != bd.itemKey) s_compareKey = bd.itemKey;
                                    else { s_ccSelKey = bd.itemKey; s_ccSelSetKey.clear(); s_ccDetailScroll = true; }
                                }
                                if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) Checklist::CycleManual(bd.itemKey);
                                const bool rowHov = ImGui::IsItemHovered();

                                bool actHov = false;
                                if (!spoil)
                                {
                                    ImGui::SameLine(0.0f, 0.0f);
                                    if (ImGui::InvisibleButton("##b_drp_act", ImVec2(actZoneW + checkReserveW, dCardH)))
                                    {
                                        if (inBadge) Checklist::CycleManual(bd.itemKey);
                                        else if (isTrk) CancelTrackedItem(bd.itemKey);
                                        else if (hasNav) { PinAndNavigateItem(bd.itemKey); s_ccSelKey = bd.itemKey; s_ccSelSetKey.clear(); }
                                        else ToggleWishlist(bd.itemKey);
                                    }
                                    actHov = ImGui::IsItemHovered() && !inBadge;
                                }
                                else
                                {
                                    ImGui::SameLine(0.0f, 0.0f);
                                    if (ImGui::InvisibleButton("##b_drp_chk", ImVec2(checkReserveW, dCardH)))
                                        Checklist::CycleManual(bd.itemKey);
                                }
                                const bool hov = rowHov || actHov || inBadge;

                                ddl->AddRectFilled(dp0, dp1, IM_COL32(14, 16, 21, 244), 3.5f * g_scale);
                                ml::ui::Widgets::DrawTexturedObsidianPanorama(ddl, ImVec2(dp0.x + 1.0f, dp0.y + 1.0f), ImVec2(dp1.x - 1.0f, dp1.y - 1.0f),
                                                                              static_cast<int>(bd.itemKey & 0xFFFFu), IM_COL32(232, 236, 244, 214), g_scale);
                                if (selD)
                                    ddl->AddRectFilled(dp0, dp1, ImGui::ColorConvertFloat4ToU32(ImVec4(kCrimson.x, kCrimson.y, kCrimson.z, 0.32f)), 3.5f * g_scale);
                                else if (hov)
                                    ddl->AddRectFilled(dp0, dp1, ImGui::ColorConvertFloat4ToU32(ImVec4(kGold.x, kGold.y, kGold.z, 0.08f)), 3.5f * g_scale);
                                ddl->AddRect(dp0, dp1, selD ? ImGui::ColorConvertFloat4ToU32(kGold) : ImGui::ColorConvertFloat4ToU32(hov ? ml::ui::Tokens::kHairlineHi : ml::ui::Tokens::kHairline), 3.5f * g_scale, 0, selD ? 1.4f * g_scale : 1.0f * g_scale);
                                ml::ui::Widgets::DrawRarityAccentBar(ddl, dp0, dp1, spoil ? 0 : dit->tier, g_scale);

                                const float th = 40.0f * g_scale;
                                const ImVec2 tp0(dp0.x + 8.0f * g_scale, dp0.y + (dCardH - th) * 0.5f);
                                const ImVec2 tp1(tp0.x + th, tp0.y + th);
                                ddl->AddRect(tp0, tp1, spoil ? IM_COL32(58, 50, 42, 160) : TierColor(dit->tier), 4.0f, 0, 1.4f);
                                DrawItemVisual(ddl, ImVec2(tp0.x + 1.5f, tp0.y + 1.5f), ImVec2(tp1.x - 1.5f, tp1.y - 1.5f),
                                               Checklist::CategoryOf(*dit), TierColor(dit->tier), dit, true, owned, 4.0f, 1.0f, spoil);

                                DrawCheckBadge(ddl, bc, 9.0f * g_scale, owned, isTrk);
                                float rightBlockLeft = dp1.x - checkReserveW;
                                if (!spoil)
                                {
                                    const ImVec2 ap0(rightBlockLeft - actPillW, midY - actPillH * 0.5f);
                                    const ImVec2 ap1(rightBlockLeft, midY + actPillH * 0.5f);
                                    const bool wishOn = !(hasNav || isTrk) && IsWishlisted(bd.itemKey);
                                    const ImU32 aBg = (isTrk || wishOn)
                                        ? (actHov ? IM_COL32(46, 104, 66, 248) : IM_COL32(34, 78, 50, 242))
                                        : (hasNav ? (actHov ? IM_COL32(147, 19, 19, 250) : IM_COL32(110, 16, 20, 238))
                                                  : (actHov ? IM_COL32(58, 50, 36, 245) : IM_COL32(34, 34, 38, 235)));
                                    ddl->AddRectFilled(ap0, ap1, aBg, actPillH * 0.5f);
                                    ddl->AddRect(ap0, ap1, (isTrk || wishOn) ? IM_COL32(84, 212, 134, 215) : IM_COL32(230, 209, 171, actHov ? 200 : 120), actPillH * 0.5f);
                                    DrawMiniTarget(ddl, ImVec2(ap0.x + 10.0f * g_scale, midY), 4.8f * g_scale, IM_COL32(246, 244, 238, 245));
                                    ddl->AddText(ImVec2(ap0.x + 17.0f * g_scale, midY - actTs.y * 0.5f), IM_COL32(248, 244, 236, 252), actLbl);
                                    rightBlockLeft = ap0.x - 8.0f * g_scale;
                                }
                                if (!bd.rate.empty())
                                {
                                    const ImVec2 rsz = ImGui::CalcTextSize(bd.rate.c_str());
                                    ddl->AddText(ImVec2(rightBlockLeft - rsz.x, midY - rsz.y * 0.5f),
                                                 ImGui::ColorConvertFloat4ToU32(kGold), bd.rate.c_str());
                                    rightBlockLeft -= (rsz.x + 8.0f * g_scale);
                                }

                                const float tx = tp1.x + 10.0f * g_scale;
                                const float lineY = midY - ImGui::GetTextLineHeight() * 0.5f;
                                const char* dispName = spoil ? "???" : ItemDisplayName(dit);
                                const ImVec2 nameSz = ImGui::CalcTextSize(dispName);
                                ddl->PushClipRect(ImVec2(tx, dp0.y), ImVec2(std::max(tx + 24.0f, rightBlockLeft - 4.0f * g_scale), dp1.y), true);
                                ddl->AddText(ImVec2(tx, lineY),
                                             (!spoil && dit->tier >= 2) ? TierColor(dit->tier) : ImGui::ColorConvertFloat4ToU32(spoil ? kMuted : kText),
                                             dispName);
                                if (!spoil)
                                {
                                    char dropMeta[128];
                                    const char* typeLbl = !bd.methods.empty() ? bd.methods.c_str()
                                        : (dit->klass.empty() ? TR(Checklist::CategoryName(Checklist::CategoryOf(*dit))) : dit->klass.c_str());
                                    snprintf(dropMeta, sizeof dropMeta, " \xC2\xB7 %s \xC2\xB7 %s", typeLbl, TR(TierNameKey(dit->tier)));
                                    ddl->AddText(ImVec2(tx + nameSz.x, lineY), ImGui::ColorConvertFloat4ToU32(kTextDim), dropMeta);
                                }
                                ddl->PopClipRect();

                                if (rowHov && !spoil)
                                {
                                    ImGui::BeginTooltip();
                                    ImGui::TextColored(dit->tier >= 2 ? ImGui::ColorConvertU32ToFloat4(TierColor(dit->tier)) : kText, "%s", dispName);
                                    ImGui::TextDisabled("%s \xC2\xB7 %s (T%d)",
                                                        dit->klass.empty() ? TR(Checklist::CategoryName(Checklist::CategoryOf(*dit))) : dit->klass.c_str(),
                                                        TR(TierNameKey(dit->tier)), dit->tier);
                                    if (!bd.methods.empty() || !bd.rate.empty())
                                        ImGui::TextColored(kGoldDim, "%s %s", bd.methods.c_str(), bd.rate.c_str());
                                    if (const Recipes::Entry* recB = Recipes::Find(dit->key))
                                        DrawItemRecipeTooltipBody(dit, recB->recipes);
                                    ImGui::EndTooltip();
                                }
                                ImGui::PopID();
                            }
                        }
                        ImGui::PopStyleVar();
                    }
                    ImGui::EndChild();
                }
            }
            else if (s_ccNav == CcNavMode::BagStorage)
            {
                Section(TR("My Bag & Storages"));
                static std::vector<Checklist::BagItemSnapshot> s_bagSnap;
                static uint64_t s_bagSnapVer = UINT64_MAX;
                static int      s_bagInvCnt = -1;
                static long long s_bagSumCopper = 0;
                static long long s_bagSumQty = 0;
                static long long s_bagCleanupCopper = 0;
                static int       s_bagCleanupUnits = 0;
                static char     s_bagQuery[64] = "";
                static int      s_bagFilter = 0; // 0=All, 1=Carried, 2=InChest, 3=CraftMat

                Recipes::BuildIndex();
                auto isCleanupCand = [&](const Checklist::BagItemSnapshot& bs, const Item* it) -> bool {
                    if (!it || bs.bagOnly <= 0) return false;
                    if (it->HasTag("quest") || it->HasTag("no-sell") || (it->HasTag("important") && it->HasTag("no-sell"))) return false;
                    if (it->klass == "damaged-gear") return true;
                    if (Rules::IsUnstackableGear(*it) && bs.total > 1) return true;
                    return (it->tier <= 1 && Recipes::UsedByIngredient(bs.key).empty());
                };

                const uint64_t bVer = Checklist::Version();
                const bool bagSnapDirty = (s_bagSnapVer != bVer || s_bagInvCnt != ls.inventoryItems);
                if (bagSnapDirty)
                {
                    s_bagSnapVer = bVer;
                    s_bagInvCnt = ls.inventoryItems;
                    s_bagSnap = Checklist::BagSnapshot();
                    std::sort(s_bagSnap.begin(), s_bagSnap.end(), [](const Checklist::BagItemSnapshot& a, const Checklist::BagItemSnapshot& b) {
                        const Item* ia = ItemDb::Find(a.key);
                        const Item* ib = ItemDb::Find(b.key);
                        const long long va = (ia && ia->value > 0) ? ia->value * a.total : 0;
                        const long long vb = (ib && ib->value > 0) ? ib->value * b.total : 0;
                        if (va != vb) return va > vb;
                        return a.total > b.total;
                    });

                    s_bagSumCopper = 0;
                    s_bagSumQty = 0;
                    s_bagCleanupCopper = 0;
                    s_bagCleanupUnits = 0;
                    for (const auto& bs : s_bagSnap)
                    {
                        s_bagSumQty += bs.total;
                        const Item* bi = ItemDb::Find(bs.key);
                        if (bi && bi->value > 0) s_bagSumCopper += bi->value * bs.total;
                        if (isCleanupCand(bs, bi))
                        {
                            ++s_bagCleanupUnits;
                            if (bi->value > 0) s_bagCleanupCopper += bi->value * bs.bagOnly;
                        }
                    }
                }

                ml::ui::Widgets::SectionCardBegin("bag_ov", TR("Inventory Overview"), nullptr, g_fontSub, g_scale);
                if (ls.bagSlots > 0)
                {
                    const float occ = std::clamp(static_cast<float>(ls.bagUsed) / static_cast<float>(ls.bagSlots), 0.0f, 1.0f);
                    const ImVec4 occCol = (occ >= 0.95f) ? kDanger : (occ >= 0.85f ? kWarn : kGood);
                    ImGui::TextColored(occCol, TR("Carried Bag: %d / %d slots (%.0f%%)  |  Unique items: %zu  |  Total units: %lld  |  Est. Value: %lld copper"),
                                       ls.bagUsed, ls.bagSlots, occ * 100.0f, s_bagSnap.size(), s_bagSumQty, s_bagSumCopper);
                }
                else
                {
                    ImGui::TextDisabled(TR("Unique items: %zu  |  Total units: %lld  |  Est. Value: %lld copper"),
                                        s_bagSnap.size(), s_bagSumQty, s_bagSumCopper);
                }
                ml::ui::Widgets::SectionCardEnd(g_scale);

                ml::ui::Widgets::SearchInput("##bag_search", TR("Search owned items in bag or chests..."),
                                             s_bagQuery, sizeof s_bagQuery, ImGui::GetContentRegionAvail().x, g_scale, false);
                const ImU32 chipGold = ImGui::ColorConvertFloat4ToU32(kGold);
                const char* bagTabs[5] = { "All", "In bag", "In chest", "Used in recipes", "Sell / Cleanup" };
                for (int bi = 0; bi < 5; ++bi)
                {
                    if (bi > 0) ImGui::SameLine();
                    if (ml::ui::Widgets::FilterChip(TR(bagTabs[bi]), s_bagFilter == bi,
                                        chipGold, g_scale, 10.0f, 4.0f))
                        s_bagFilter = bi;
                }
                if (s_bagFilter == 4)
                {
                    ImGui::SameLine();
                    if (PrettyButton(TR("Nearest Shop"), false, nullptr, 10.0f, 4.0f, 5.0f))
                    {
                        Checklist::StationCoord sc{};
                        if (Checklist::FindNearestBySource("Loja", ls.hasPos ? ls.playerX : 0.0f, ls.hasPos ? ls.playerZ : 0.0f, &sc))
                        {
                            const uint32_t pid = MapPins::AddPin(sc.x, sc.y, sc.z, PinKind::Custom, 0, TR("Shop / Vendor"), TranslateCoordSource(sc.source), 0.0f);
                            if (pid) MapPins::FollowPin(pid);
                            events::SetWorldMapPin(sc.x, sc.y, sc.z, 0);
                            State::Get().Notify(TR("GPS set to nearest Shop."), 2400);
                        }
                        else State::Get().Notify(TR("No Shop coordinates indexed."), 2200);
                    }
                    ImGui::TextColored(kWarn, TR("Sell candidates in bag: %d item(s)  |  Est. list value: %lld copper"),
                                       s_bagCleanupUnits, s_bagCleanupCopper);
                }
                ml::ui::Widgets::GradientDivider(g_scale, 3.0f);

                static std::vector<const Checklist::BagItemSnapshot*> s_filtBag;
                static int         s_lastBagFilter = -1;
                static std::string s_lastBagQuery;
                if (bagSnapDirty || s_lastBagFilter != s_bagFilter || s_lastBagQuery != s_bagQuery)
                {
                    const std::string bq = Lower(s_bagQuery);
                    s_filtBag.clear();
                    s_filtBag.reserve(s_bagSnap.size());
                    for (const auto& bs : s_bagSnap)
                    {
                        if (s_bagFilter == 1 && bs.bagOnly <= 0) continue;
                        if (s_bagFilter == 2 && bs.inStorage <= 0) continue;
                        if (s_bagFilter == 3 && Recipes::UsedByIngredient(bs.key).empty()) continue;
                        const Item* it = ItemDb::Find(bs.key);
                        if (!it) continue;
                        if (s_bagFilter == 4 && !isCleanupCand(bs, it)) continue;
                        if (!bq.empty() && !Contains(it->name, bq) && !Contains(Checklist::PtBrName(bs.key), bq) && !Contains(it->klass, bq))
                            continue;
                        s_filtBag.push_back(&bs);
                    }
                    s_lastBagFilter = s_bagFilter;
                    s_lastBagQuery = s_bagQuery;
                }

                if (s_filtBag.empty())
                {
                    ml::ui::Widgets::DrawEmptyState(TR("My Bag & Storages"), TR("No matching items seen in your bag or storages yet. Open your inventory or a chest once to populate."), g_fontSub, g_scale, 130.0f);
                }
                else if (ImGui::BeginChild("##bag_scroll", ImVec2(0, 0), ImGuiChildFlags_None))
                {
                    ImDrawList* bdl = ImGui::GetWindowDrawList();
                    const float bCardH = 48.0f * g_scale;
                    const float bGap   = 4.0f * g_scale;
                    const float rowH   = bCardH + bGap;
                    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, bGap));
                    ImGuiListClipper clipper;
                    clipper.Begin(static_cast<int>(s_filtBag.size()), rowH);
                    while (clipper.Step())
                    {
                        for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r)
                        {
                            const Checklist::BagItemSnapshot* bs = s_filtBag[r];
                            const Item* it = ItemDb::Find(bs->key);
                            if (!it) { ImGui::Dummy(ImVec2(0, bCardH)); continue; }
                            const bool isSel = (s_ccSelKey == it->key);
                            const ChecklistCat cat = Checklist::CategoryOf(*it);
                            ImGui::PushID(static_cast<int>(it->key) + 77100);
                            const ImVec2 p0 = ImGui::GetCursorScreenPos();
                            const ImVec2 p1(p0.x + ImGui::GetContentRegionAvail().x, p0.y + bCardH);
                            if (ImGui::InvisibleButton("##brow", ImVec2(p1.x - p0.x, bCardH)))
                            {
                                s_ccSelKey = it->key;
                                s_ccSelSetKey.clear();
                                s_ccDetailScroll = true;
                            }
                            const bool hov = ImGui::IsItemHovered();
                            bdl->AddRectFilled(p0, p1, IM_COL32(14, 16, 21, 244), 3.5f * g_scale);
                            ml::ui::Widgets::DrawTexturedObsidianPanorama(bdl, ImVec2(p0.x + 1.0f, p0.y + 1.0f), ImVec2(p1.x - 1.0f, p1.y - 1.0f),
                                                                          static_cast<int>(it->key & 0xFFFFu), IM_COL32(232, 236, 244, 214), g_scale);
                            if (isSel)
                                bdl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(kCrimson.x, kCrimson.y, kCrimson.z, 0.32f)), 3.5f * g_scale);
                            else if (hov)
                                bdl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(kGold.x, kGold.y, kGold.z, 0.08f)), 3.5f * g_scale);
                            bdl->AddRect(p0, p1, isSel ? ImGui::ColorConvertFloat4ToU32(kGold) : ImGui::ColorConvertFloat4ToU32(hov ? ml::ui::Tokens::kHairlineHi : ml::ui::Tokens::kHairline), 3.5f * g_scale, 0, isSel ? 1.4f * g_scale : 1.0f * g_scale);
                            ml::ui::Widgets::DrawRarityAccentBar(bdl, p0, p1, it->tier, g_scale);

                            const float th = 40.0f * g_scale;
                            const ImVec2 tp0(p0.x + 8.0f * g_scale, p0.y + (bCardH - th) * 0.5f);
                            const ImVec2 tp1(tp0.x + th, tp0.y + th);
                            bdl->AddRect(tp0, tp1, TierColor(it->tier), 4.0f, 0, 1.4f);
                            DrawItemVisual(bdl, ImVec2(tp0.x + 1.5f, tp0.y + 1.5f), ImVec2(tp1.x - 1.5f, tp1.y - 1.5f),
                                           cat, TierColor(it->tier), it, false, true, 4.0f);

                            char countsBuf[128];
                            snprintf(countsBuf, sizeof countsBuf, TR("Bag: %lld  |  Chest: %lld  |  Total: %lld"),
                                     bs->bagOnly, bs->inStorage, bs->total);
                            const ImVec2 cs = ImGui::CalcTextSize(countsBuf);
                            const float midY = (p0.y + p1.y) * 0.5f;
                            const float lineY = midY - ImGui::GetTextLineHeight() * 0.5f;
                            const float tx = tp1.x + 10.0f * g_scale;
                            const char* dispName = ItemDisplayName(it);
                            const ImVec2 nameSz = ImGui::CalcTextSize(dispName);
                            char metaBuf[128];
                            snprintf(metaBuf, sizeof metaBuf, " \xC2\xB7 %s \xC2\xB7 %s",
                                     it->klass.empty() ? TR(Checklist::CategoryName(cat)) : it->klass.c_str(),
                                     TR(TierNameKey(it->tier)));
                            bdl->PushClipRect(ImVec2(tx, p0.y), ImVec2(std::max(tx + 30.0f, p1.x - cs.x - 16 * g_scale), p1.y), true);
                            bdl->AddText(ImVec2(tx, lineY),
                                         it->tier >= 2 ? TierColor(it->tier) : ImGui::ColorConvertFloat4ToU32(kText),
                                         dispName);
                            bdl->AddText(ImVec2(tx + nameSz.x, lineY), ImGui::ColorConvertFloat4ToU32(kTextDim), metaBuf);
                            bdl->PopClipRect();
                            bdl->AddText(ImVec2(p1.x - cs.x - 10 * g_scale, midY - cs.y * 0.5f),
                                         ImGui::ColorConvertFloat4ToU32(bs->inStorage > 0 ? kGold : kGood), countsBuf);
                            if (hov)
                            {
                                ImGui::BeginTooltip();
                                ImGui::TextColored(it->tier >= 2 ? ImGui::ColorConvertU32ToFloat4(TierColor(it->tier)) : kText, "%s", dispName);
                                ImGui::TextDisabled("%s \xC2\xB7 %s (T%d)",
                                                    it->klass.empty() ? TR(Checklist::CategoryName(cat)) : it->klass.c_str(),
                                                    TR(TierNameKey(it->tier)), it->tier);
                                if (const Recipes::Entry* recBag = Recipes::Find(it->key))
                                    DrawItemRecipeTooltipBody(it, recBag->recipes);
                                ImGui::EndTooltip();
                            }
                            ImGui::PopID();
                        }
                    }
                    ImGui::PopStyleVar();
                }
                ImGui::EndChild();
            }
            else if (s_ccNav == CcNavMode::Wishlist)
            {
                EnsureWishlistLoaded();
                Section(TR("Pinned Goals"));
                {
                    bool goalAutoChanged = false;
                    if (ml::ui::Widgets::Toggle(TR("Auto-loot missing goal ingredients"), &opt.autoLootGoals,
                                                TR("Collects materials needed for Pinned Goals even if their category is off (quests & theft remain protected)."),
                                                g_scale))
                    {
                        optChanged = true;
                        goalAutoChanged = true;
                    }
                    if (optChanged && goalAutoChanged) { MapPins::SetOptions(opt); optChanged = false; }
                    ml::ui::Widgets::Toggle(TR("Expand sub-recipes (raw materials)"), &s_expandSubRecipes,
                                            TR("Recursively decomposes intermediate craft materials down to raw gatherable ingredients."),
                                            g_scale);
                }
                if (s_wishlistGoals.empty())
                {
                    ml::ui::Widgets::DrawEmptyState(TR("Pinned Goals"), TR("No goals pinned yet. Click \"Pin goal\" on any item to track it and sum its crafting materials."), g_fontSub, g_scale, 130.0f);
                }
                else
                {
                    if (PrettyButton(TR("Clear all goals"), false, nullptr, 12.0f, 4.5f, 3.0f))
                        ClearWishlist();
                    ImGui::SameLine();
                    if (PrettyButton(TR("Goals HUD"), s_goalsHudVisible, nullptr, 12.0f, 4.5f, 3.0f))
                    {
                        s_goalsHudVisible = !s_goalsHudVisible;
                        SaveWishlist();
                    }

                    // Shared cache (also consumed by SyncGoalNeedsIfDirty) - no per-frame recompute.
                    const std::vector<GoalAggMat>& aggMats = GetWishAggMats();
                    SyncGoalNeedsIfDirty();

                    // First guidable missing material. Besides the aggregation (s_wishAggStamp covers wishlist /
                    // checklist version / expand flag), it depends on:
                    //  - findNearByKey(): only key presence matters -> nearSetStamp (hash of the nearby key set);
                    //  - OwnedIngredientCount(): live bag counts not covered by Checklist::Version -> bag epoch.
                    static uint32_t    s_firstGuideKey = 0;
                    static std::string s_firstGuideName;
                    static uint64_t    s_firstGuideAggStamp = UINT64_MAX;
                    static uint64_t    s_firstGuideNearStamp = 0;
                    static uint64_t    s_firstGuideBagEpoch = UINT64_MAX;
                    {
                        const uint64_t bagEp = WishBagEpoch();
                        if (s_firstGuideAggStamp != s_wishAggStamp || s_firstGuideNearStamp != nearSetStamp ||
                            s_firstGuideBagEpoch != bagEp)
                        {
                            s_firstGuideAggStamp  = s_wishAggStamp;
                            s_firstGuideNearStamp = nearSetStamp;
                            s_firstGuideBagEpoch  = bagEp;
                            s_firstGuideKey = 0;
                            s_firstGuideName.clear();
                            for (const GoalAggMat& am : aggMats)
                            {
                                if (!am.key) continue;
                                if (OwnedIngredientCount(am.key, am.tagSpec) >= am.need) continue;
                                Checklist::ItemCoord dummy{};
                                if (findNearByKey(am.key) || Checklist::CoordsOf(am.key, &dummy))
                                {
                                    s_firstGuideKey = am.key;
                                    s_firstGuideName = am.name;
                                    break;
                                }
                            }
                        }
                    }
                    const uint32_t     firstGuideKey  = s_firstGuideKey;
                    const std::string& firstGuideName = s_firstGuideName;
                    static std::string s_goalGuideMsg;
                    static ULONGLONG s_goalGuideAt = 0;
                    if (firstGuideKey)
                    {
                        ImGui::SameLine();
                        const ImVec4 gFill(0.46f, 0.08f, 0.10f, 0.96f);
                        if (PrettyButton(TR("Guide missing material"), true, &gFill, 12.0f, 4.5f, 3.0f))
                        {
                            if (PinAndNavigateItem(firstGuideKey))
                            {
                                s_ccSelKey = firstGuideKey;
                                s_ccSelSetKey.clear();
                                s_ccDetailScroll = true;
                                s_goalGuideMsg = firstGuideName + " -> " + TR("Pinned on World Map (known location)!");
                                s_goalGuideAt = GetTickCount64();
                            }
                        }
                    }
                    ImGui::SameLine();
                    if (PrettyButton(TR("Start GPS Route"), true, nullptr, 12.0f, 4.5f, 3.0f))
                    {
                        std::vector<RouteStop> stops;
                        for (const WishlistGoal& g : s_wishlistGoals)
                        {
                            if (Checklist::IsOwned(g.key)) continue;
                            Checklist::ItemCoord ic{};
                            const Item* gi = ItemDb::Find(g.key);
                            if (gi && Checklist::CoordsOf(g.key, &ic) && IsAcquireCoord(ic))
                                stops.push_back({ g.key, ic.x, ic.y, ic.z, ItemDisplayName(gi) });
                        }
                        for (const GoalAggMat& am : aggMats)
                        {
                            if (!am.key || OwnedIngredientCount(am.key, am.tagSpec) >= am.need) continue;
                            Checklist::ItemCoord ic{};
                            if (Checklist::CoordsOf(am.key, &ic) && IsAcquireCoord(ic))
                                stops.push_back({ am.key, ic.x, ic.y, ic.z, am.name });
                        }
                        StartChainRoute(TR("Pinned Goals"), std::move(stops), ls.playerX, ls.playerZ, ls.hasPos);
                    }
                    ImGui::SameLine();
                    if (PrettyButton(TR("Copy missing list"), false, nullptr, 11.0f, 4.5f, 3.0f))
                    {
                        std::string clip = "=== Master Looter ===\n";
                        for (const GoalAggMat& am : aggMats)
                        {
                            const long long have = OwnedIngredientCount(am.key, am.tagSpec);
                            if (have < am.need)
                            {
                                char ln[160];
                                snprintf(ln, sizeof ln, "- %s: faltam %lld (%lld/%d)\n",
                                         am.name.c_str(), am.need - have, have, am.need);
                                clip += ln;
                            }
                        }
                        ImGui::SetClipboardText(clip.c_str());
                        s_goalGuideMsg = TR("Missing materials list copied to clipboard!");
                        s_goalGuideAt = GetTickCount64();
                    }
                    ImGui::SameLine();
                    ImGui::BeginDisabled(!ls.hasPos);
                    if (PrettyButton(TR("Nearest Blacksmith"), false, nullptr, 11.0f, 4.5f, 3.0f))
                    {
                        Checklist::StationCoord sc{};
                        if (Checklist::FindNearestBySource("Ferreiro", ls.playerX, ls.playerZ, &sc))
                        {
                            const uint32_t pid = MapPins::AddPin(sc.x, sc.y, sc.z, PinKind::Custom, sc.key, TR("Blacksmith"), "", 8.0f);
                            if (pid) MapPins::FollowPin(pid);
                            events::SetWorldMapPin(sc.x, sc.y, sc.z, 0);
                            s_goalGuideMsg = TR("Nearest Blacksmith pinned on map!");
                            s_goalGuideAt = GetTickCount64();
                        }
                    }
                    ImGui::EndDisabled();
                    if (!s_goalGuideMsg.empty() && (GetTickCount64() - s_goalGuideAt) < 4500)
                        ImGui::TextColored(kGold, "%s", s_goalGuideMsg.c_str());
                    ImGui::Spacing();

                    if (ImGui::BeginChild("##cc_wish_scroll", ImVec2(0, 0), ImGuiChildFlags_None))
                    {
                        ImDrawList* wdl = ImGui::GetWindowDrawList();
                        Recipes::BuildIndex();
                        uint32_t removeKey = 0;
                        const std::vector<WishlistGoal> snapGoals = s_wishlistGoals;

                        // Per-goal derived data cache. Recipe strings key on (s_wishlistVersion, Checklist::Version())
                        // (+ catalog size, since Recipes::BuildIndex rebuilds on catalog growth); readiness additionally keys on
                        // the bag epoch because owned ingredient counts change without a Checklist version bump.
                        struct WishGoalDerived { std::string recChk; int bh = 0; int bt = 0; bool rdy = false; int batch = 0; };
                        static std::unordered_map<uint32_t, WishGoalDerived> s_wishGoalDerived;
                        static uint64_t s_wgdWishVer  = 0;
                        static uint64_t s_wgdChkVer   = UINT64_MAX;
                        static size_t   s_wgdCatSize  = SIZE_MAX;
                        static uint64_t s_wgdBagEpoch = UINT64_MAX;
                        {
                            const uint64_t wv = s_wishlistVersion;
                            const uint64_t cv = Checklist::Version();
                            const size_t   cs = Checklist::Catalog().size();
                            const uint64_t be = WishBagEpoch();
                            const bool recDirty = (s_wgdWishVer != wv || s_wgdChkVer != cv || s_wgdCatSize != cs);
                            if (recDirty)
                            {
                                s_wgdWishVer = wv; s_wgdChkVer = cv; s_wgdCatSize = cs;
                                s_wishGoalDerived.clear();
                                for (const WishlistGoal& g : snapGoals)
                                {
                                    WishGoalDerived d;
                                    if (const Recipes::Entry* re = Recipes::Find(g.key))
                                        d.recChk = re->recipes;
                                    else
                                        d.recChk = ExtractEquipmentCraftRecipe(g.key);
                                    s_wishGoalDerived[g.key] = std::move(d);
                                }
                            }
                            if (recDirty || s_wgdBagEpoch != be)
                            {
                                s_wgdBagEpoch = be;
                                for (auto& kv : s_wishGoalDerived)
                                {
                                    WishGoalDerived& d = kv.second;
                                    d.bh = d.bt = d.batch = 0;
                                    d.rdy = !d.recChk.empty() && BestRecipeReadiness(d.recChk, &d.bh, &d.bt);
                                    if (d.rdy)
                                    {
                                        Recipes::Evaluation ev{};
                                        if (Recipes::EvaluateLive(kv.first, &ev)) d.batch = ev.craftable;
                                    }
                                }
                            }
                        }

                        for (size_t wi = 0; wi < snapGoals.size(); ++wi)
                        {
                            const uint32_t wk = snapGoals[wi].key;
                            const int wqty = snapGoals[wi].qty;
                            const Item* it = ItemDb::Find(wk);
                            if (!it) continue;
                            const bool owned = Checklist::IsOwned(wk);
                            const ChecklistCat wCat = Checklist::CategoryOf(*it);
                            ImGui::PushID(static_cast<int>(wk) + 84000);
                            const float ch = 48.0f * g_scale;
                            const ImVec2 p0 = ImGui::GetCursorScreenPos();
                            const ImVec2 p1(p0.x + ImGui::GetContentRegionAvail().x, p0.y + ch);
                            const float ctrlReserveW = 190.0f * g_scale;
                            if (ImGui::InvisibleButton("##wrow", ImVec2(std::max(120.0f, p1.x - p0.x - ctrlReserveW), ch)))
                            {
                                s_ccSelKey = wk;
                                s_ccSelSetKey.clear();
                                s_ccDetailScroll = true;
                            }
                            const bool hov = ImGui::IsItemHovered();
                            wdl->AddRectFilled(p0, p1, IM_COL32(14, 16, 21, 244), 4.0f * g_scale);
                            ml::ui::Widgets::DrawTexturedObsidianPanorama(wdl, ImVec2(p0.x + 1.0f, p0.y + 1.0f), ImVec2(p1.x - 1.0f, p1.y - 1.0f),
                                                                          static_cast<int>(wk & 0xFFFFu), IM_COL32(232, 236, 244, 214), g_scale);
                            if (s_ccSelKey == wk)
                                wdl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(kCrimson.x, kCrimson.y, kCrimson.z, 0.32f)), 4.0f * g_scale);
                            else if (hov)
                                wdl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(kGold.x, kGold.y, kGold.z, 0.08f)), 4.0f * g_scale);
                            wdl->AddRect(p0, p1, (s_ccSelKey == wk) ? ImGui::ColorConvertFloat4ToU32(kGold) : ImGui::ColorConvertFloat4ToU32(hov ? ml::ui::Tokens::kHairlineHi : ml::ui::Tokens::kHairline), 4.0f * g_scale, 0, (s_ccSelKey == wk) ? 1.4f * g_scale : 1.0f * g_scale);
                            ml::ui::Widgets::DrawRarityAccentBar(wdl, p0, p1, it->tier, g_scale);
                            const float th = 40.0f * g_scale;
                            const ImVec2 tp0(p0.x + 8.0f * g_scale, p0.y + (ch - th) * 0.5f);
                            const ImVec2 tp1(tp0.x + th, tp0.y + th);
                            wdl->AddRect(tp0, tp1, TierColor(it->tier), 4.0f, 0, 1.4f);
                            DrawItemVisual(wdl, ImVec2(tp0.x + 1.5f, tp0.y + 1.5f), ImVec2(tp1.x - 1.5f, tp1.y - 1.5f),
                                           wCat, TierColor(it->tier), it, true, owned, 4.0f, 1.0f, false);

                            const float midY = (p0.y + p1.y) * 0.5f;
                            const float lineY = midY - ImGui::GetTextLineHeight() * 0.5f;
                            const float tx = tp1.x + 10.0f * g_scale;
                            float textRightLim = p1.x - ctrlReserveW - 6.0f * g_scale;

                            const auto wgdIt = s_wishGoalDerived.find(wk);
                            if (wgdIt != s_wishGoalDerived.end() && !wgdIt->second.recChk.empty() && wgdIt->second.rdy)
                            {
                                const int wb = wgdIt->second.batch;
                                char rdyBuf[48];
                                snprintf(rdyBuf, sizeof rdyBuf, "%s x%d", TR("READY"), std::max(1, wb));
                                const ImVec2 rsz = ImGui::CalcTextSize(rdyBuf);
                                const float rpw = rsz.x + 12.0f * g_scale;
                                const float rph = rsz.y + 4.0f * g_scale;
                                const ImVec2 rp0(textRightLim - rpw, midY - rph * 0.5f);
                                const ImVec2 rp1(textRightLim, midY + rph * 0.5f);
                                if (rp0.x > tx + 40.0f * g_scale)
                                {
                                    wdl->AddRectFilled(rp0, rp1, IM_COL32(34, 92, 54, 235), 4.0f * g_scale);
                                    wdl->AddRect(rp0, rp1, IM_COL32(92, 212, 138, 205), 4.0f * g_scale);
                                    wdl->AddText(ImVec2(rp0.x + 6.0f * g_scale, midY - rsz.y * 0.5f), IM_COL32(180, 248, 202, 255), rdyBuf);
                                    textRightLim = rp0.x - 8.0f * g_scale;
                                }
                            }

                            const char* dispName = ItemDisplayName(it);
                            const ImVec2 nameSz = ImGui::CalcTextSize(dispName);
                            char wMeta[128];
                            snprintf(wMeta, sizeof wMeta, " \xC2\xB7 %s \xC2\xB7 %s",
                                     it->klass.empty() ? TR(Checklist::CategoryName(wCat)) : it->klass.c_str(),
                                     TR(TierNameKey(it->tier)));
                            wdl->PushClipRect(ImVec2(tx, p0.y), ImVec2(std::max(tx + 30.0f, textRightLim), p1.y), true);
                            wdl->AddText(ImVec2(tx, lineY),
                                         it->tier >= 2 ? TierColor(it->tier) : ImGui::ColorConvertFloat4ToU32(kText),
                                         dispName);
                            wdl->AddText(ImVec2(tx + nameSz.x, lineY), ImGui::ColorConvertFloat4ToU32(kTextDim), wMeta);
                            wdl->PopClipRect();

                            if (hov)
                            {
                                ImGui::BeginTooltip();
                                ImGui::TextColored(it->tier >= 2 ? ImGui::ColorConvertU32ToFloat4(TierColor(it->tier)) : kText, "%s", dispName);
                                ImGui::TextDisabled("%s \xC2\xB7 %s (T%d)",
                                                    it->klass.empty() ? TR(Checklist::CategoryName(wCat)) : it->klass.c_str(),
                                                    TR(TierNameKey(it->tier)), it->tier);
                                if (wgdIt != s_wishGoalDerived.end() && !wgdIt->second.recChk.empty())
                                    DrawItemRecipeTooltipBody(it, wgdIt->second.recChk);
                                ImGui::EndTooltip();
                            }

                            const float btnY = p0.y + (ch - 26 * g_scale) * 0.5f;
                            ImGui::SetCursorScreenPos(ImVec2(p1.x - ctrlReserveW + 6 * g_scale, btnY));
                            if (PrettyButton("-##qdec", false, nullptr, 8.0f, 3.5f, 8.0f))
                                SetWishlistQty(wk, wqty - 1);
                            ImGui::SameLine(0.0f, 5.0f * g_scale);
                            char qTxt[16];
                            snprintf(qTxt, sizeof qTxt, "x%d", wqty);
                            ImGui::AlignTextToFramePadding();
                            ImGui::TextColored(kGold, "%s", qTxt);
                            ImGui::SameLine(0.0f, 5.0f * g_scale);
                            if (PrettyButton("+##qinc", false, nullptr, 8.0f, 3.5f, 8.0f))
                                SetWishlistQty(wk, wqty + 1);
                            ImGui::SameLine(0.0f, 8.0f * g_scale);
                            if (PrettyButton(TR("Remove goal"), false, nullptr, 10.0f, 3.5f, 9.0f))
                                removeKey = wk;
                            ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y + 4 * g_scale));
                            ImGui::PopID();
                        }
                        if (removeKey) ToggleWishlist(removeKey);

                        if (!aggMats.empty())
                        {
                            ImGui::Spacing();
                            Section(TR("Total materials needed"));
                            for (size_t mi = 0; mi < aggMats.size(); ++mi)
                            {
                                const GoalAggMat& am = aggMats[mi];
                                char uidBuf[32];
                                snprintf(uidBuf, sizeof uidBuf, "mat%zu", mi);
                                if (DrawIngredientChip(uidBuf, am.name, am.key, am.tagSpec, am.need,
                                                       mi > 0, w1.x - 16 * g_scale, 11.0f, 5.0f, 10.0f) && am.key)
                                {
                                    s_ccSelKey = am.key;
                                    s_ccSelSetKey.clear();
                                    s_ccDetailScroll = true;
                                }
                                if (am.key && ImGui::BeginPopupContextItem(uidBuf))
                                {
                                    if (ImGui::MenuItem(TR("Inspect item")))
                                    {
                                        s_ccSelKey = am.key;
                                        s_ccSelSetKey.clear();
                                        s_ccDetailScroll = true;
                                    }
                                    if (ImGui::MenuItem(TR("Guide on map")))
                                    {
                                        if (PinAndNavigateItem(am.key))
                                        {
                                            s_ccSelKey = am.key;
                                            s_ccSelSetKey.clear();
                                            s_ccDetailScroll = true;
                                        }
                                    }
                                    ImGui::EndPopup();
                                }
                            }
                        }
                    }
                    ImGui::EndChild();
                }
            }
            else if (s_ccNav == CcNavMode::Overview)
            {
                if (ImGui::BeginChild("##cc_ov_scroll", ImVec2(0, 0), ImGuiChildFlags_None))
                {
                    if (s_ccRestoreCenterScroll && s_ccSetBack.nav == CcNavMode::Overview)
                    {
                        ImGui::SetScrollY(s_ccRestoreScrollY);
                        s_ccRestoreCenterScroll = false;
                    }
                    s_ccOverviewScrollY = ImGui::GetScrollY();
                    ImDrawList* ovdl = ImGui::GetWindowDrawList();

                    // First-run dismissible onboarding banner when starting fresh in Tracker-Only mode
                    if (!c.firstRunModeBannerDismissed)
                    {
                        const float bw = std::max(120.0f * g_scale, ImGui::GetContentRegionAvail().x - 12.0f * g_scale);
                        const float bh = 62.0f * g_scale;
                        const ImVec2 bp0 = ImGui::GetCursorScreenPos();
                        const ImVec2 bp1(bp0.x + bw, bp0.y + bh);
                        const ImU32 goldU32 = ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kGoldChamp);

                        ovdl->AddRectFilled(bp0, bp1, IM_COL32(16, 18, 24, 244), 4.0f * g_scale);
                        ovdl->AddRectFilled(bp0, ImVec2(bp0.x + 3.5f * g_scale, bp1.y), goldU32, 2.0f * g_scale);
                        ovdl->AddRect(bp0, bp1, IM_COL32(216, 185, 121, 145), 4.0f * g_scale, 0, 1.0f * g_scale);

                        ImFont* bTitleFont = g_fontSub ? g_fontSub : ImGui::GetFont();
                        ImFont* bBodyFont  = g_fontSmall ? g_fontSmall : ImGui::GetFont();
                        const char* chooseLbl = TR("Choose Mode...");
                        const char* gotItLbl  = TR("Got it");
                        const float btnChooseW = ImGui::CalcTextSize(chooseLbl).x + 22.0f * g_scale;
                        const float btnGotItW  = ImGui::CalcTextSize(gotItLbl).x + 22.0f * g_scale;
                        const float btnCloseW  = 26.0f * g_scale;
                        const float btnsTotalW = btnChooseW + btnGotItW + btnCloseW + 16.0f * g_scale;
                        const float textMaxW   = std::max(80.0f * g_scale, bw - btnsTotalW - 28.0f * g_scale);

                        ovdl->AddText(bTitleFont, bTitleFont->FontSize,
                                      ImVec2(bp0.x + 14.0f * g_scale, bp0.y + 8.0f * g_scale),
                                      goldU32, TR("Started in Tracker-Only Mode"));
                        ovdl->PushClipRect(ImVec2(bp0.x + 14.0f * g_scale, bp0.y + 8.0f * g_scale + bTitleFont->FontSize),
                                           ImVec2(bp0.x + 14.0f * g_scale + textMaxW, bp1.y - 4.0f * g_scale), true);
                        ovdl->AddText(bBodyFont, bBodyFont->FontSize,
                                      ImVec2(bp0.x + 14.0f * g_scale, bp0.y + 10.0f * g_scale + bTitleFont->FontSize),
                                      ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kMutedText),
                                      TR("Auto-loot, F10/F11 hotkeys and bag expansion start off on fresh installs. Use the Mode button in the top bar anytime to enable Auto-Loot or Full mode."),
                                      nullptr, textMaxW);
                        ovdl->PopClipRect();

                        const float btnY = bp0.y + (bh - 28.0f * g_scale) * 0.5f;
                        ImGui::SetCursorScreenPos(ImVec2(bp1.x - btnsTotalW - 8.0f * g_scale, btnY));
                        if (PrettyButton(chooseLbl, false, nullptr, 10.0f, 4.5f, 3.0f))
                            s_openTopModePopupNext = true;
                        ImGui::SameLine(0.0f, 6.0f * g_scale);
                        if (PrettyButton(gotItLbl, true, nullptr, 10.0f, 4.5f, 3.0f))
                        {
                            c.firstRunModeBannerDismissed = true;
                            Settings::MarkDirty();
                            Settings::Save();
                        }
                        ImGui::SameLine(0.0f, 6.0f * g_scale);
                        if (PrettyButton("X##dismiss_first_run", false, nullptr, 8.0f, 4.5f, 3.0f))
                        {
                            c.firstRunModeBannerDismissed = true;
                            Settings::MarkDirty();
                            Settings::Save();
                        }

                        ImGui::SetCursorScreenPos(ImVec2(bp0.x, bp1.y + 10.0f * g_scale));
                    }

                    // Tactical Graduated Ruler Showcase (Overall collection mastery + 4 clickable category columns)
                    const float panelH = 154.0f * g_scale;
                    const ImVec2 rp0 = ImGui::GetCursorScreenPos();
                    // Keep the overview frame visually clear of the scrollbar track.
                    const float rw = std::max(120.0f * g_scale, ImGui::GetContentRegionAvail().x - 12.0f * g_scale);
                    const ImVec2 rp1(rp0.x + rw, rp0.y + panelH);
                    const ImU32 hairlineU32   = ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kHairline);
                    const ImU32 ivoryU32      = ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kIvoryText);
                    const ImU32 tickTextU32   = ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kDisabledText);
                    const ImVec4 accentVec    = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
                    const ImU32 accentU32     = ImGui::ColorConvertFloat4ToU32(accentVec);

                    // 1) Seamless panoramic obsidian background + subtle dark vignette + 9-slice gold filigree
                    ovdl->AddRectFilled(rp0, rp1, IM_COL32(8, 10, 14, 248), 4.0f * g_scale);
                    const float rpInset = 2.0f * g_scale;
                    ml::ui::Widgets::DrawTexturedObsidianPanorama(ovdl, ImVec2(rp0.x + rpInset, rp0.y + rpInset),
                                                                  ImVec2(rp1.x - rpInset, rp1.y - rpInset),
                                                                  101, IM_COL32(236, 238, 245, 245), g_scale);
                    ovdl->AddRectFilledMultiColor(rp0, ImVec2(rp1.x, rp0.y + panelH * 0.44f),
                                                  IM_COL32(5, 6, 9, 72), IM_COL32(5, 6, 9, 72),
                                                  IM_COL32(5, 6, 9, 0), IM_COL32(5, 6, 9, 0));
                    ovdl->AddRectFilledMultiColor(ImVec2(rp0.x, rp0.y + panelH * 0.54f), rp1,
                                                  IM_COL32(5, 6, 9, 0), IM_COL32(5, 6, 9, 0),
                                                  IM_COL32(5, 6, 9, 86), IM_COL32(5, 6, 9, 86));
                    const float edgeVigW = std::min(48.0f * g_scale, rw * 0.14f);
                    ovdl->AddRectFilledMultiColor(rp0, ImVec2(rp0.x + edgeVigW, rp1.y),
                                                  IM_COL32(5, 6, 9, 64), IM_COL32(5, 6, 9, 0),
                                                  IM_COL32(5, 6, 9, 0), IM_COL32(5, 6, 9, 64));
                    ovdl->AddRectFilledMultiColor(ImVec2(rp1.x - edgeVigW, rp0.y), rp1,
                                                  IM_COL32(5, 6, 9, 0), IM_COL32(5, 6, 9, 64),
                                                  IM_COL32(5, 6, 9, 64), IM_COL32(5, 6, 9, 0));
                    if (const ImTextureID frameTex = ml::hooks::GetCardFiligreeFrameTex())
                    {
                        const ImU32 frameTint = (accentU32 & 0x00FFFFFFu) | (225u << 24);
                        const float dstCorner = std::min({ rw * 0.18f, 42.0f * g_scale, panelH * 0.34f });
                        ml::ui::Widgets::DrawImage9Slice(ovdl, frameTex, rp0, rp1, ImVec2(512.0f, 640.0f), 156.0f, frameTint, dstCorner);
                    }
                    else
                    {
                        ovdl->AddRect(rp0, rp1, hairlineU32, 6.0f * g_scale, 0, 1.0f * g_scale);
                    }
                    ImDrawList* dl = ovdl; // ensure every subsequent Overview block draws into ##cc_ov_scroll's clipped drawlist

                {
                    ImFont* smFont   = g_fontSmall ? g_fontSmall : ImGui::GetFont();
                    const float smSz = smFont->FontSize;
                    ImFont* bodyFont = g_fontBody ? g_fontBody : ImGui::GetFont();
                    const float bodySz = bodyFont->FontSize;

                    const float rulerX0 = rp0.x + 20.0f * g_scale;
                    const float rulerX1 = rp1.x - 20.0f * g_scale;
                    const float rulerW  = std::max(40.0f * g_scale, rulerX1 - rulerX0);
                    const float trackY0 = rp0.y + 47.0f * g_scale;
                    const float trackH  = 14.0f * g_scale;
                    const float trackY1 = trackY0 + trackH;
                    const float capW    = ml::ui::Widgets::OrnateRulerCapWidth(rulerW, trackH);
                    const float trackX0 = rulerX0 + capW;
                    const float trackX1 = rulerX1 - capW;
                    const float trackW  = std::max(24.0f * g_scale, trackX1 - trackX0);

                    // Upper band: Collection Mastery header + 0%-100% graduated ruler
                    auto utf8UpperBuf = [](const char* src, char* out, size_t outSz) -> const char* {
                        if (!out || outSz == 0) return "";
                        if (!src) { out[0] = '\0'; return out; }
                        size_t len = std::min(std::strlen(src), outSz - 1);
                        std::memcpy(out, src, len);
                        out[len] = '\0';
                        for (size_t k = 0; k < len; ++k)
                        {
                            unsigned char ch = static_cast<unsigned char>(out[k]);
                            if (ch >= 'a' && ch <= 'z')
                            {
                                out[k] = static_cast<char>(ch - ('a' - 'A'));
                            }
                            else if (ch == 0xC3 && k + 1 < len)
                            {
                                unsigned char c2 = static_cast<unsigned char>(out[k + 1]);
                                if (c2 >= 0xA0 && c2 <= 0xBE && c2 != 0xB7)
                                    out[k + 1] = static_cast<char>(c2 - 0x20);
                                ++k;
                            }
                        }
                        return out;
                    };

                    char hdrRight[48];
                    snprintf(hdrRight, sizeof hdrRight, "%.0f%%  (%d / %d)", allPct * 100.0f, stats.owned, stats.total);
                    const ImVec2 hdrRSz = smFont->CalcTextSizeA(smSz, FLT_MAX, 0.0f, hdrRight);
                    const float hdrMaxLeftW = std::max(24.0f * g_scale, trackW - hdrRSz.x - 12.0f * g_scale);
                    char hdrUpper[128], hdrLeft[128];
                    utf8UpperBuf(TR("Collection Mastery"), hdrUpper, sizeof hdrUpper);
                    FitCardLabelBuf(smFont, smSz, hdrUpper, hdrMaxLeftW, hdrLeft, sizeof hdrLeft);
                    const float hdrY = rp0.y + 10.5f * g_scale;
                    dl->AddText(smFont, smSz, ImVec2(trackX0, hdrY), accentU32, hdrLeft);
                    dl->AddText(smFont, smSz, ImVec2(trackX1 - hdrRSz.x, hdrY), ivoryU32, hdrRight);

                    const float tickLblY = rp0.y + 28.0f * g_scale;

                    // Labels 0%, 25%, 50%, 75%, 100% aligned directly above the diamond milestone marks
                    constexpr int kMajorMarks[5] = { 0, 25, 50, 75, 100 };
                    const bool compactLabels = (trackW < 240.0f * g_scale);
                    for (int mi = 0; mi < 5; ++mi)
                    {
                        const int pct = kMajorMarks[mi];
                        if (compactLabels && (pct == 25 || pct == 75)) continue;
                        const float tx = trackX0 + trackW * (static_cast<float>(pct) / 100.0f);
                        char lbl[8];
                        snprintf(lbl, sizeof lbl, "%d%%", pct);
                        const ImVec2 lsz = smFont->CalcTextSizeA(smSz, FLT_MAX, 0.0f, lbl);
                        const float lx = std::clamp(tx - lsz.x * 0.5f, trackX0, trackX1 - lsz.x);
                        dl->AddText(smFont, smSz, ImVec2(lx, tickLblY), tickTextU32, lbl);
                    }

                    // Ornate graduated ruler bar with diamond end-caps, metallic gradient, milestones & glowing tip diamond
                    ml::ui::Widgets::DrawOrnateRulerBar(dl, ImVec2(rulerX0, trackY0), ImVec2(rulerX1, trackY1),
                                                        stats.owned > 0 ? std::clamp(allPct, 0.0f, 1.0f) : 0.0f,
                                                        accentU32, g_scale, true);

                    // Ornamental double horizontal split between upper ruler and lower 4 symmetrical columns
                    const float splitY = rp0.y + 70.0f * g_scale;
                    dl->AddLine(ImVec2(rp0.x + 10.0f * g_scale, splitY), ImVec2(rp1.x - 10.0f * g_scale, splitY),
                                (accentU32 & 0x00FFFFFFu) | (105u << 24), 1.0f * g_scale);
                    dl->AddLine(ImVec2(rp0.x + 18.0f * g_scale, splitY + 2.0f * g_scale),
                                ImVec2(rp1.x - 18.0f * g_scale, splitY + 2.0f * g_scale),
                                (accentU32 & 0x00FFFFFFu) | (38u << 24), 1.0f * g_scale);

                    // Lower band: 4 equal interactive category columns with runic watermarks & mini ornate bars
                    const float colW = rw / 4.0f;
                    const float barH = 7.0f * g_scale;
                    const float barY1 = rp1.y - 20.0f * g_scale;
                    const float barY0 = barY1 - barH;
                    const float line1Y = splitY + 9.0f * g_scale;
                    const float line2Y = line1Y + bodySz + 3.0f * g_scale;
                    const ImU32 hoverBgU32 = (accentU32 & 0x00FFFFFFu) | (24u << 24);
                    const ImU32 colDivU32  = (accentU32 & 0x00FFFFFFu) | (74u << 24);

                    const MountPetCounts ovMp = CachedMountPetCounts();
                    for (int i = 0; i < 4; ++i)
                    {
                        const ChecklistCat cat = static_cast<ChecklistCat>(i);
                        int ct = stats.catTotal[i], co = stats.catOwned[i];
                        if (cat == ChecklistCat::MountsPets)
                        {
                            ct += ovMp.mountsTot + ovMp.petsTot;
                            co += ovMp.mountsOwn + ovMp.petsOwn;
                        }
                        const float cf = ct > 0
                            ? static_cast<float>(co) / static_cast<float>(ct)
                            : 0.0f;
                        const float cx0 = rp0.x + colW * i;
                        const float cx1 = (i == 3) ? rp1.x : (rp0.x + colW * (i + 1));

                        if (i > 0)
                        {
                            dl->AddLine(ImVec2(cx0, splitY + 6.0f * g_scale), ImVec2(cx0, rp1.y - 8.0f * g_scale),
                                        colDivU32, 1.0f * g_scale);
                        }

                        ImGui::SetCursorScreenPos(ImVec2(cx0, splitY));
                        ImGui::PushID(8600 + i);
                        if (ImGui::InvisibleButton("##ov_col", ImVec2(std::max(1.0f, cx1 - cx0), std::max(1.0f, rp1.y - splitY))))
                        {
                            s_ccNav = CcNavMode::Category;
                            s_ccCat = i;
                            s_ccSub = -1;
                        }
                        const bool colHov = ImGui::IsItemHovered();
                        ImGui::PopID();

                        if (colHov)
                        {
                            dl->AddRectFilled(ImVec2(cx0 + 2.0f * g_scale, splitY + 2.0f * g_scale),
                                              ImVec2(cx1 - 2.0f * g_scale, rp1.y - 2.0f * g_scale),
                                              hoverBgU32, 2.0f * g_scale);
                        }

                        // Runic sigil watermark behind column text (clipped to cell bounds)
                        {
                            const ImVec2 cellClip0(cx0 + 2.0f * g_scale, splitY + 2.0f * g_scale);
                            const ImVec2 cellClip1(cx1 - 2.0f * g_scale, rp1.y - 3.0f * g_scale);
                            dl->PushClipRect(cellClip0, cellClip1, true);
                            const float cellH = rp1.y - splitY;
                            const float sigilSz = std::min((cx1 - cx0) * 0.65f, cellH * 1.08f);
                            const float scx = (cx0 + cx1) * 0.5f;
                            const float scy = splitY + cellH * 0.48f;
                            const int sr = static_cast<int>(158.0f * 0.50f + accentVec.x * 255.0f * 0.50f);
                            const int sg = static_cast<int>(154.0f * 0.50f + accentVec.y * 255.0f * 0.50f);
                            const int sb = static_cast<int>(146.0f * 0.50f + accentVec.z * 255.0f * 0.50f);
                            const ImU32 sigilTint = IM_COL32(static_cast<int>(sr * 0.78f),
                                                             static_cast<int>(sg * 0.78f),
                                                             static_cast<int>(sb * 0.78f),
                                                             colHov ? 26 : 18);
                            const ImTextureID sigilTex = ml::ui::Widgets::GetSigilTexture(CategorySigilType(cat));
                            if (sigilTex)
                            {
                                const float half = sigilSz * 0.5f;
                                dl->AddImage(sigilTex,
                                             ImVec2(scx - half, scy - half),
                                             ImVec2(scx + half, scy + half),
                                             ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), sigilTint);
                            }
                            else
                            {
                                dl->AddCircle(ImVec2(scx, scy), sigilSz * 0.42f, sigilTint, 36, 1.2f * g_scale);
                                dl->AddCircle(ImVec2(scx, scy), sigilSz * 0.34f, sigilTint, 32, 1.0f * g_scale);
                            }
                            dl->PopClipRect();
                        }

                        const float cellPadL = (i == 0) ? 20.0f * g_scale : 14.0f * g_scale;
                        const float cellPadR = (i == 3) ? 20.0f * g_scale : 14.0f * g_scale;
                        const float cellX0 = cx0 + cellPadL;
                        const float cellX1 = cx1 - cellPadR;
                        const float cellW  = std::max(20.0f * g_scale, cellX1 - cellX0);

                        char catUpper[96], catTitle[96], statBuf[40], catStat[48];
                        utf8UpperBuf(TR(Checklist::CategoryName(cat)), catUpper, sizeof catUpper);
                        FitCardLabelBuf(bodyFont, bodySz, catUpper, cellW, catTitle, sizeof catTitle);
                        snprintf(statBuf, sizeof statBuf, "%.0f%% \xC2\xB7 %d / %d", cf * 100.0f, co, ct);
                        FitCardLabelBuf(smFont, smSz, statBuf, cellW, catStat, sizeof catStat);

                        dl->AddText(bodyFont, bodySz, ImVec2(cellX0, line1Y), colHov ? accentU32 : ivoryU32, catTitle);
                        dl->AddText(smFont, smSz, ImVec2(cellX0, line2Y), ivoryU32, catStat);

                        // Ornate mini progress bar at cell bottom
                        ml::ui::Widgets::DrawOrnateRulerBar(dl, ImVec2(cellX0, barY0), ImVec2(cellX1, barY1),
                                                            co > 0 ? std::clamp(cf, 0.0f, 1.0f) : 0.0f,
                                                            accentU32, g_scale, false);
                    }
                }
                ImGui::SetCursorScreenPos(ImVec2(rp0.x, rp1.y + 8 * g_scale));

                // Compact Tier & Highlights progress strip (Tier 5, Tier 4, Tier 3, Sets, Craft)
                {
                    struct OvHighlights { int t5Own = 0, t5Tot = 0, t4Own = 0, t4Tot = 0, t3Own = 0, t3Tot = 0, sOwn = 0, sTot = 0, cOwn = 0, cTot = 0; };
                    static OvHighlights s_ovHi;
                    static uint64_t s_ovHiVer = UINT64_MAX;
                    const uint64_t cv = Checklist::Version();
                    if (s_ovHiVer != cv && !Checklist::Catalog().empty())
                    {
                        s_ovHiVer = cv;
                        s_ovHi = OvHighlights{};
                        for (const CachedItemMeta& m : Checklist::Catalog())
                        {
                            if (!m.item) continue;
                            if (m.item->tier >= 5) { ++s_ovHi.t5Tot; if (Checklist::IsOwned(m.item->key)) ++s_ovHi.t5Own; }
                            else if (m.item->tier == 4) { ++s_ovHi.t4Tot; if (Checklist::IsOwned(m.item->key)) ++s_ovHi.t4Own; }
                            else if (m.item->tier == 3) { ++s_ovHi.t3Tot; if (Checklist::IsOwned(m.item->key)) ++s_ovHi.t3Own; }
                        }
                        const auto& sets = Checklist::ItemSets();
                        s_ovHi.sTot = static_cast<int>(sets.size());
                        for (const auto& s : sets)
                        {
                            int oc = 0;
                            for (uint32_t pk : s.itemKeys) if (Checklist::IsOwned(pk)) ++oc;
                            if (!s.itemKeys.empty() && oc == static_cast<int>(s.itemKeys.size())) ++s_ovHi.sOwn;
                        }
                        Recipes::GearCraftStats(&s_ovHi.cOwn, &s_ovHi.cTot);
                    }
                    struct HiChip { const char* lbl; int o; int t; ImU32 col; int action; };
                    const HiChip chips[5] = {
                        { TR("Tier 5 (Legendary)"), s_ovHi.t5Own, s_ovHi.t5Tot, TierColor(5), 0 },
                        { TR("Tier 4 (Epic)"),      s_ovHi.t4Own, s_ovHi.t4Tot, TierColor(4), 1 },
                        { TR("Tier 3 (Rare)"),      s_ovHi.t3Own, s_ovHi.t3Tot, TierColor(3), 2 },
                        { TR("Completed Sets"),     s_ovHi.sOwn,  s_ovHi.sTot,  ImGui::ColorConvertFloat4ToU32(kGold), 3 },
                        { TR("Craftable Gear"),     s_ovHi.cOwn,  s_ovHi.cTot,  ImGui::ColorConvertFloat4ToU32(kGood), 4 },
                    };
                    const float chipGap = 7.0f * g_scale;
                    const float chipW = std::max(90.0f * g_scale, (rw - chipGap * 4.0f) / 5.0f);
                    const float chipH = 46.0f * g_scale;
                    for (int hi = 0; hi < 5; ++hi)
                    {
                        if (hi > 0) ImGui::SameLine(0.0f, chipGap);
                        ImGui::PushID(8810 + hi);
                        const ImVec2 hp0 = ImGui::GetCursorScreenPos();
                        const ImVec2 hp1(hp0.x + chipW, hp0.y + chipH);
                        if (ImGui::InvisibleButton("##ovchip", ImVec2(chipW, chipH)))
                        {
                            s_ccNav = CcNavMode::Category;
                            s_ccCat = static_cast<int>(ChecklistCat::Gear);
                            if (chips[hi].action == 3)      s_ccSub = -2;
                            else if (chips[hi].action == 4) s_ccSub = -3;
                            else { s_ccSub = -1; s_sortMode = 2; }
                        }
                        const bool chov = ImGui::IsItemHovered();
                        dl->AddRectFilled(hp0, hp1, IM_COL32(10, 11, 15, 246), 3.0f * g_scale);
                        ml::ui::Widgets::DrawTexturedObsidianPanorama(dl, ImVec2(hp0.x + 1.0f, hp0.y + 1.0f),
                                                                      ImVec2(hp1.x - 1.0f, hp1.y - 1.0f),
                                                                      200 + hi, IM_COL32(236, 238, 245, 242), g_scale);

                        // Subtle thematic radial/leftward aura in each card's accent color
                        {
                            const int cr = static_cast<int>((chips[hi].col >> IM_COL32_R_SHIFT) & 0xFFu);
                            const int cg = static_cast<int>((chips[hi].col >> IM_COL32_G_SHIFT) & 0xFFu);
                            const int cb = static_cast<int>((chips[hi].col >> IM_COL32_B_SHIFT) & 0xFFu);
                            dl->PushClipRect(hp0, hp1, true);
                            dl->AddCircleFilled(ImVec2(hp0.x + 14.0f * g_scale, (hp0.y + hp1.y) * 0.5f),
                                                chipH * 0.95f, IM_COL32(cr, cg, cb, chov ? 36 : 22), 24);
                            dl->AddRectFilledMultiColor(hp0, ImVec2(hp0.x + chipW * 0.65f, hp1.y),
                                                        IM_COL32(cr, cg, cb, chov ? 42 : 28), IM_COL32(cr, cg, cb, 0),
                                                        IM_COL32(cr, cg, cb, 0), IM_COL32(cr, cg, cb, chov ? 42 : 28));
                            dl->PopClipRect();
                        }

                        if (const ImTextureID frameTex = ml::hooks::GetCardFiligreeFrameTex())
                        {
                            const ImU32 chipFrameTint = (chips[hi].col & 0x00FFFFFFu) | ((chov ? 245u : 215u) << 24);
                            const float chipCorner = std::min({ chipW * 0.16f, chipH * 0.42f, 22.0f * g_scale });
                            ml::ui::Widgets::DrawImage9Slice(dl, frameTex, hp0, hp1, ImVec2(512.0f, 640.0f), 156.0f, chipFrameTint, chipCorner);
                        }
                        else
                        {
                            dl->AddRect(hp0, hp1, chov ? ImGui::ColorConvertFloat4ToU32(kGold) : IM_COL32(134, 118, 91, 145), 4.0f * g_scale);
                        }

                        // Left accent bar inset from filigree border
                        dl->AddRectFilled(ImVec2(hp0.x + 6.0f * g_scale, hp0.y + 6.0f * g_scale),
                                          ImVec2(hp0.x + 9.5f * g_scale, hp1.y - 6.0f * g_scale),
                                          chips[hi].col, 1.5f * g_scale);

                        const float textX = hp0.x + 16.0f * g_scale;
                        const float textMaxW = std::max(20.0f * g_scale, hp1.x - 10.0f * g_scale - textX);
                        char fittedLbl[96];
                        FitCardLabelBuf(ImGui::GetFont(), ImGui::GetFontSize(), chips[hi].lbl, textMaxW, fittedLbl, sizeof fittedLbl);
                        dl->PushClipRect(ImVec2(textX, hp0.y + 2.0f * g_scale), ImVec2(hp1.x - 8.0f * g_scale, hp1.y - 2.0f * g_scale), true);
                        dl->AddText(ImVec2(textX, hp0.y + 6.0f * g_scale), chips[hi].col, fittedLbl);
                        char cbuf[32];
                        snprintf(cbuf, sizeof cbuf, "%d / %d", chips[hi].o, chips[hi].t);
                        dl->AddText(ImVec2(textX, hp0.y + 24.0f * g_scale), ivoryU32, cbuf);
                        dl->PopClipRect();
                        ImGui::PopID();
                    }
                    ImGui::Dummy(ImVec2(0, 4 * g_scale));
                }

                // "Next missing nearby": nearest unowned items (including pop-in Set / Tier 3+ gear & Abyss items)
                // using the shared 50m SpatialIndex + 1-click GPS Guide.
                {
                    struct MissCand { uint32_t key; float dist; float x, y, z; bool detected; };
                    static std::vector<MissCand> s_ovMiss;
                    static ULONGLONG s_ovMissAt = 0;
                    static uint64_t  s_ovMissVer = UINT64_MAX;
                    static uint64_t  s_ovMissNearStamp = 0;
                    const ULONGLONG nowMsM = GetTickCount64();
                    if (ls.hasPos && (s_ovMissVer != Checklist::Version() || s_ovMissNearStamp != nearSetStamp || (nowMsM - s_ovMissAt) >= 3500))
                    {
                        s_ovMissVer = Checklist::Version();
                        s_ovMissNearStamp = nearSetStamp;
                        s_ovMissAt = nowMsM;
                        s_ovMiss.clear();

                        auto upsertMiss = [&](uint32_t key, float dist, float x, float y, float z, bool detected) {
                            for (MissCand& mc : s_ovMiss)
                            {
                                if (mc.key != key) continue;
                                if ((detected && !mc.detected) || (detected == mc.detected && dist < mc.dist))
                                {
                                    mc.dist = dist; mc.x = x; mc.y = y; mc.z = z; mc.detected = detected;
                                }
                                return;
                            }
                            s_ovMiss.push_back({ key, dist, x, y, z, detected });
                        };

                        // 1) Absorb pop-in Set / Tier 3+ gear & live scanner hits near the player right now
                        for (const loot::Nearby& sl : s_ovNearSlots)
                        {
                            if (!sl.itemKey || Checklist::IsOwned(sl.itemKey)) continue;
                            const Item* it = ItemDb::Find(sl.itemKey);
                            if (!IsPopInGearItem(it)) continue;
                            upsertMiss(sl.itemKey, sl.dist, sl.x, sl.y, sl.z, sl.eid != 0);
                        }
                        for (int i = 0; i < s_nearN; ++i)
                        {
                            const uint32_t k = s_nearRows[i].itemKey;
                            if (!k || Checklist::IsOwned(k)) continue;
                            const Item* it = ItemDb::Find(k);
                            if (!it) continue;
                            const ChecklistCat cat = Checklist::CategoryOf(*it);
                            if (!(IsPopInGearItem(it) || cat == ChecklistCat::Abyss || cat == ChecklistCat::AbyssGear)) continue;
                            upsertMiss(k, s_nearRows[i].dist, s_nearRows[i].x, s_nearRows[i].y, s_nearRows[i].z, true);
                        }

                        // 2) Query shared 50x50m SpatialIndex instead of scanning Checklist::Catalog() linearly
                        RadarCache::SpatialIndex& idx = RadarCache::HudCache();
                        idx.EnsureLoaded();
                        RadarCache::StaticQuery sq{};
                        sq.px = ls.playerX;
                        sq.pz = ls.playerZ;
                        sq.radius = 2000.0f;
                        sq.categoryMask = (1u << static_cast<int>(ChecklistCat::Count)) - 1u;
                        sq.rarityMask = 0x3Fu;
                        sq.hideOwned = true;
                        sq.hideOpenedChests = false;
                        sq.acquireOnly = true;
                        const auto& nodes = idx.QueryStatic(sq, Checklist::Version(), OpenedChests::Version());
                        for (const RadarCache::StaticNode& sn : nodes)
                        {
                            const Item* it = ItemDb::Find(sn.key);
                            if (!it || Checklist::IsOwned(it->key)) continue;
                            const ChecklistCat cat = Checklist::CategoryOf(*it);
                            if (!(IsPopInGearItem(it) || cat == ChecklistCat::Abyss || cat == ChecklistCat::AbyssGear)) continue;
                            const float d = hypotf(sn.x - ls.playerX, sn.z - ls.playerZ);
                            upsertMiss(it->key, d, sn.x, sn.y, sn.z, false);
                        }

                        std::sort(s_ovMiss.begin(), s_ovMiss.end(), [](const MissCand& a, const MissCand& b) {
                            if (a.detected != b.detected) return a.detected;
                            return a.dist < b.dist;
                        });
                        if (s_ovMiss.size() > 5) s_ovMiss.resize(5);
                    }
                    CollectionSection(TR("Next missing nearby"));
                    ImGui::TextDisabled("%s", TR("Not yet obtained in this collection. Distances are straight-line; the game map computes the route."));
                    if (s_ovMiss.empty())
                    {
                        ml::ui::Widgets::DrawEmptyState(TR("Next missing nearby"), TR("No missing items with coordinates found near you yet."), g_fontSub, g_scale, 78.0f);
                    }
                    else
                    {
                        const float gapM = 8.0f * g_scale;
                        const float scrollSafeW = std::max(1.0f, ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ScrollbarSize - 10.0f * g_scale);
                        const float preferredTileW = 190.0f * g_scale;
                        const int mCols = std::clamp(static_cast<int>((scrollSafeW + gapM) / (preferredTileW + gapM)), 1, 5);
                        const float mTileW = std::max(80.0f * g_scale,
                                                      (scrollSafeW - gapM * static_cast<float>(mCols - 1)) / static_cast<float>(mCols));
                        for (size_t mi = 0; mi < s_ovMiss.size(); ++mi)
                        {
                            const MissCand& mc = s_ovMiss[mi];
                            const Item* it = ItemDb::Find(mc.key);
                            if (!it) continue;
                            if (mi > 0 && mi % mCols != 0) ImGui::SameLine(0.0f, gapM);
                            ImGui::PushID(static_cast<int>(mc.key) + 9100);
                            ImGui::BeginGroup();
                            const ImVec2 p0 = ImGui::GetCursorScreenPos();
                            const float rowCardH = 88.0f * g_scale;
                            const ImVec2 p1(p0.x + mTileW, p0.y + rowCardH);
                            if (ImGui::InvisibleButton("##mcard", ImVec2(mTileW, rowCardH)))
                            {
                                s_ccSelKey = it->key;
                                s_ccSelSetKey.clear();
                                s_ccDetailScroll = true;
                            }
                            const bool hov = ImGui::IsItemHovered();
                            const ImU32 tierCol = opt.noSpoilers ? IM_COL32(154, 150, 142, 255) : TierColor(it->tier);
                            dl->AddRectFilled(p0, p1, IM_COL32(10, 11, 15, 246), 3.0f * g_scale);
                            ml::ui::Widgets::DrawTexturedObsidianPanorama(dl, ImVec2(p0.x + 1.0f, p0.y + 1.0f),
                                                                          ImVec2(p1.x - 1.0f, p1.y - 1.0f),
                                                                          static_cast<int>(mc.key & 0xFFFFu), IM_COL32(236, 238, 245, 242), g_scale);
                            ml::ui::Widgets::DrawWideBannerFrame(
                                dl, p0, p1,
                                (tierCol & 0x00FFFFFFu) | ((hov ? 250u : 225u) << 24),
                                g_scale);

                            ImFont* smFont = g_fontSmall ? g_fontSmall : ImGui::GetFont();
                            const float smSz = smFont->FontSize;
                            char dBuf[24];
                            FormatDist(mc.dist, dBuf, sizeof dBuf);
                            const char* sourceLabel = TR(mc.detected ? "Now" : "Catalog");
                            const ImVec2 distSz = smFont->CalcTextSizeA(smSz, FLT_MAX, 0.0f, dBuf);
                            const float ir = 15.5f * g_scale;
                            const float iconBoxW = ir * 2.0f + 3.0f * g_scale;
                            const float gapCenter = 18.0f * g_scale;
                            const float halfGap = gapCenter * 0.5f;
                            const float minPadX = 12.0f * g_scale;
                            const float leftSideW = iconBoxW + 8.0f * g_scale + distSz.x;
                            const float cardCenterX = p0.x + mTileW * 0.5f;
                            const float minLeftX = p0.x + minPadX;
                            const float maxRightX = p1.x - minPadX;

                            const float ip0X = std::max(minLeftX, cardCenterX - halfGap - leftSideW);
                            const ImVec2 ic(ip0X + ir + 1.5f * g_scale, p0.y + 26.0f * g_scale);
                            const ImVec2 ip0(ip0X, ic.y - ir - 1.5f * g_scale);
                            const ImVec2 ip1(ip0X + iconBoxW, ic.y + ir + 1.5f * g_scale);
                            dl->AddRectFilled(ip0, ip1, IM_COL32(10, 11, 14, 240), 3.0f * g_scale);
                            dl->AddRect(ip0, ip1, (tierCol & 0x00FFFFFFu) | (125u << 24), 3.0f * g_scale, 0, 1.0f * g_scale);
                            DrawItemVisual(dl, ImVec2(ic.x - ir, ic.y - ir), ImVec2(ic.x + ir, ic.y + ir),
                                           Checklist::CategoryOf(*it), tierCol, it, false, false, 3.0f, 1.0f, opt.noSpoilers);

                            const float distX = ip1.x + 8.0f * g_scale;
                            const float distY = ic.y - distSz.y * 0.5f;
                            const float srcX = std::max(cardCenterX + halfGap, distX + distSz.x + 6.0f * g_scale);
                            const float srcMaxW = std::max(20.0f * g_scale, maxRightX - srcX);
                            char fittedSrc[64];
                            FitCardLabelBuf(smFont, smSz, sourceLabel, srcMaxW, fittedSrc, sizeof fittedSrc);
                            const ImVec2 srcSz = smFont->CalcTextSizeA(smSz, FLT_MAX, 0.0f, fittedSrc);
                            const float srcY = ic.y - srcSz.y * 0.5f;
                            dl->AddText(smFont, smSz, ImVec2(distX, distY), ImGui::ColorConvertFloat4ToU32(kGold), dBuf);
                            dl->AddText(smFont, smSz, ImVec2(srcX, srcY),
                                        ImGui::ColorConvertFloat4ToU32(mc.detected ? kGood : kTextDim), fittedSrc);

                            const float divY = p0.y + 50.0f * g_scale;
                            ml::ui::Widgets::DrawOrnateDivider(
                                dl,
                                p0.x + 12.0f * g_scale,
                                p1.x - 12.0f * g_scale,
                                divY,
                                tierCol,
                                g_scale);

                            const float textMaxW = std::max(24.0f * g_scale, mTileW - 28.0f * g_scale);
                            const char* rawTitle = opt.noSpoilers ? "???" : ItemDisplayName(it);
                            char fittedTitle[160];
                            bool titleTrunc = false;
                            FitCardLabelBuf(ImGui::GetFont(), ImGui::GetFontSize(), rawTitle, textMaxW, fittedTitle, sizeof fittedTitle, &titleTrunc);
                            const ImVec2 titleSz = ImGui::CalcTextSize(fittedTitle);
                            const float titleX = p0.x + (mTileW - titleSz.x) * 0.5f;
                            const float titleY = divY + ((p1.y - divY) - ImGui::GetTextLineHeight()) * 0.5f - 2.0f * g_scale;
                            dl->PushClipRect(ImVec2(p0.x + 12.0f * g_scale, divY + 2.0f * g_scale),
                                             ImVec2(p1.x - 12.0f * g_scale, p1.y - 6.0f * g_scale), true);
                            dl->AddText(ImVec2(titleX, titleY), ImGui::ColorConvertFloat4ToU32(kText), fittedTitle);
                            dl->PopClipRect();
                            if (hov && titleTrunc)
                                ImGui::SetTooltip("%s", rawTitle);

                            const float btnW = mTileW;
                            const float btnH = 26.0f * g_scale;
                            ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y + 4.0f * g_scale));
                            if (ml::ui::Widgets::DrawTopRectButton("##guide_btn", TR("Guide"), ImVec2(btnW, btnH), g_scale, false))
                            {
                                const uint32_t pid = MapPins::AddPin(mc.x, mc.y, mc.z, PinKind::Collectible, it->key, ItemDisplayName(it), "", 4.0f);
                                if (pid) MapPins::FollowPin(pid);
                                Checklist::SetTrackedKey(it->key);
                                events::SetWorldMapPin(mc.x, mc.y, mc.z, 0);
                            }
                            ImGui::EndGroup();
                            ImGui::PopID();
                        }
                    }
                }

                // "Ten Collections" wide rows with preview tiles + mini ornate ruler & percentage badge
                ImGui::Dummy(ImVec2(0, 7.0f * g_scale));
                CollectionSection(TR("Collections progress"));
                ImGui::TextDisabled("%s", TR("Progress by collection. Select a row to browse its items."));
                {
                    const MountPetCounts ovMp = CachedMountPetCounts();
                    for (int ci = 0; ci < static_cast<int>(ChecklistCat::Count); ++ci)
                    {
                        const ChecklistCat cat = static_cast<ChecklistCat>(ci);
                        int ct = stats.catTotal[ci], co = stats.catOwned[ci];
                        if (cat == ChecklistCat::MountsPets)
                        {
                            ct += ovMp.mountsTot + ovMp.petsTot;
                            co += ovMp.mountsOwn + ovMp.petsOwn;
                        }
                        const float cf = ct > 0 ? static_cast<float>(co) / static_cast<float>(ct) : 0.0f;
                        const float rowH = 82.0f * g_scale;
                        const ImVec2 p0 = ImGui::GetCursorScreenPos();
                        const float scrollSafeW = ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ScrollbarSize - 10.0f * g_scale;
                        const ImVec2 p1(p0.x + std::max(80.0f * g_scale, scrollSafeW), p0.y + rowH);
                        ImGui::PushID(8100 + ci);
                        if (ImGui::InvisibleButton("##ovrow", ImVec2(p1.x - p0.x, rowH)))
                        {
                            s_ccNav = CcNavMode::Category;
                            s_ccCat = ci;
                            s_ccSub = -1;
                        }
                        const bool hov = ImGui::IsItemHovered();
                        const ImU32 goldU32 = ImGui::ColorConvertFloat4ToU32(kGold);
                        const float bgInset = 2.0f * g_scale;
                        const ImVec2 bgP0(p0.x + bgInset, p0.y + bgInset);
                        const ImVec2 bgP1(p1.x - bgInset, p1.y - bgInset);
                        dl->AddRectFilled(bgP0, bgP1, IM_COL32(10, 11, 15, 246), 2.0f * g_scale);
                        ml::ui::Widgets::DrawTexturedObsidianPanorama(dl, bgP0, bgP1, ci, IM_COL32(236, 238, 245, 246), g_scale);
                        if (hov)
                            dl->AddRectFilled(bgP0, bgP1, (goldU32 & 0x00FFFFFFu) | (24u << 24), 2.0f * g_scale);
                        ml::ui::Widgets::DrawWideBannerFrame(
                            dl, p0, p1,
                            hov ? IM_COL32(236, 200, 126, 242) : IM_COL32(205, 172, 106, 215),
                            g_scale);

                        // Preview icon tiles (up to 3 signature items from this collection)
                        static const Item* s_catSamples[static_cast<int>(ChecklistCat::Count)][3] = {};
                        static size_t s_catSampleInitSize = 0;
                        const auto& catCatalog = Checklist::Catalog();
                        if (s_catSampleInitSize != catCatalog.size() && !catCatalog.empty())
                        {
                            s_catSampleInitSize = catCatalog.size();
                            for (int cci = 0; cci < static_cast<int>(ChecklistCat::Count); ++cci)
                                for (int s = 0; s < 3; ++s) s_catSamples[cci][s] = nullptr;
                            for (const CachedItemMeta& m : catCatalog)
                            {
                                const int cci = static_cast<int>(m.cat);
                                for (int s = 0; s < 3; ++s)
                                {
                                    if (!s_catSamples[cci][s]) { s_catSamples[cci][s] = m.item; break; }
                                    if (m.item->tier > s_catSamples[cci][s]->tier && s == 2)
                                    {
                                        s_catSamples[cci][2] = m.item;
                                        break;
                                    }
                                }
                            }
                        }
                        const float ts = 52 * g_scale;
                        const float tgap = 7 * g_scale;
                        const float baseTx = p0.x + 14 * g_scale;
                        const float baseTy = p0.y + (rowH - ts) * 0.5f;
                        const ImU32 thumbBgCol = IM_COL32(11, 13, 17, 252);
                        const ImTextureID thumbFrameTex = ml::hooks::GetThumbFrameGoldTex();
                        const ImU32 firstThumbTint = hov ? IM_COL32(250, 214, 134, 255) : IM_COL32(238, 200, 120, 245);
                        const ImU32 otherThumbTint = hov ? IM_COL32(196, 166, 108, 228) : IM_COL32(175, 148, 96, 205);
                        const float visPad = 5.0f * g_scale;
                        auto drawThumbSlot = [&](ImVec2 tp0, ImVec2 tp1, bool isFirst, const Item* samp) {
                            if (isFirst)
                            {
                                // Subtle outer golden halo around the signature first thumbnail
                                dl->AddRectFilled(ImVec2(tp0.x - 4.0f * g_scale, tp0.y - 4.0f * g_scale),
                                                  ImVec2(tp1.x + 4.0f * g_scale, tp1.y + 4.0f * g_scale),
                                                  IM_COL32(238, 200, 120, 24), 5.0f * g_scale);
                                dl->AddRectFilled(ImVec2(tp0.x - 2.0f * g_scale, tp0.y - 2.0f * g_scale),
                                                  ImVec2(tp1.x + 2.0f * g_scale, tp1.y + 2.0f * g_scale),
                                                  IM_COL32(238, 200, 120, 48), 3.5f * g_scale);
                            }
                            dl->AddRectFilled(tp0, tp1, thumbBgCol, 2.5f * g_scale);
                            if (samp)
                            {
                                DrawItemVisual(dl, ImVec2(tp0.x + visPad, tp0.y + visPad),
                                               ImVec2(tp1.x - visPad, tp1.y - visPad),
                                               cat, goldU32, samp, false, true, 3.0f);
                            }
                            else
                            {
                                DrawCategoryEmblem(dl, ImVec2((tp0.x + tp1.x) * 0.5f, (tp0.y + tp1.y) * 0.5f),
                                                   ts * 0.36f, cat, goldU32);
                            }
                            const ImU32 frameTint = isFirst ? firstThumbTint : otherThumbTint;
                            if (thumbFrameTex)
                                dl->AddImage(thumbFrameTex, tp0, tp1, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), frameTint);
                            else
                                dl->AddRect(tp0, tp1, frameTint, 2.5f * g_scale, 0, 1.2f * g_scale);
                        };
                        int tileCount = 0;
                        for (int s = 0; s < 3; ++s)
                        {
                            const Item* samp = s_catSamples[ci][s];
                            if (!samp) continue;
                            const ImVec2 tp0(baseTx + s * (ts + tgap), baseTy);
                            const ImVec2 tp1(tp0.x + ts, tp0.y + ts);
                            drawThumbSlot(tp0, tp1, s == 0, samp);
                            ++tileCount;
                        }
                        if (tileCount == 0)
                        {
                            const ImVec2 tp0(baseTx, baseTy);
                            const ImVec2 tp1(tp0.x + ts, tp0.y + ts);
                            drawThumbSlot(tp0, tp1, true, nullptr);
                            tileCount = 1;
                        }
                        ImFont* smFont = g_fontSmall ? g_fontSmall : ImGui::GetFont();
                        const float smSz = smFont->FontSize;
                        const float textX = baseTx + 3 * (ts + tgap) + 14 * g_scale;
                        char rcnt[32], rpct[16];
                        snprintf(rcnt, sizeof rcnt, "%d / %d", co, ct);
                        snprintf(rpct, sizeof rpct, "%.0f %%", cf * 100.0f);

                        const float badgeR = 28.0f * g_scale;
                        const ImVec2 badgeC(p1.x - 18.0f * g_scale - badgeR, p0.y + rowH * 0.5f);
                        if (const ImTextureID medTex = ml::hooks::GetMedallionGoldTex())
                        {
                            dl->AddImage(medTex,
                                         ImVec2(badgeC.x - badgeR, badgeC.y - badgeR),
                                         ImVec2(badgeC.x + badgeR, badgeC.y + badgeR),
                                         ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                                         hov ? IM_COL32(255, 248, 232, 255) : IM_COL32(246, 240, 228, 250));
                        }
                        else
                        {
                            dl->AddCircleFilled(badgeC, badgeR, IM_COL32(13, 15, 20, 248), 28);
                            dl->AddCircle(badgeC, badgeR, (goldU32 & 0x00FFFFFFu) | ((hov ? 235u : 175u) << 24), 28, 1.0f * g_scale);
                            dl->AddCircle(badgeC, badgeR - 2.3f * g_scale, (goldU32 & 0x00FFFFFFu) | (88u << 24), 28, 1.0f * g_scale);
                        }
                        const ImVec2 ps = smFont->CalcTextSizeA(smSz, FLT_MAX, 0.0f, rpct);
                        dl->AddText(smFont, smSz, ImVec2(badgeC.x - ps.x * 0.5f, badgeC.y - ps.y * 0.5f),
                                    ImGui::ColorConvertFloat4ToU32(kText), rpct);

                        const float rulerX1 = badgeC.x - badgeR - 12.0f * g_scale;
                        const float maxRulerAvail = std::max(70.0f * g_scale, rulerX1 - textX - 140.0f * g_scale);
                        const float rulerW = std::min(155.0f * g_scale, maxRulerAvail);
                        const float rulerX0 = rulerX1 - rulerW;
                        const float rulerH = 8.0f * g_scale;
                        const float fracY = p0.y + 18.0f * g_scale;
                        const float rulerY0 = fracY + smSz + 8.0f * g_scale;
                        const float rulerY1 = rulerY0 + rulerH;

                        const ImVec2 cs = smFont->CalcTextSizeA(smSz, FLT_MAX, 0.0f, rcnt);
                        const float cntX = rulerX1 - cs.x;
                        dl->AddText(smFont, smSz, ImVec2(cntX, fracY), ImGui::ColorConvertFloat4ToU32(kGoldDim), rcnt);

                        ml::ui::Widgets::DrawOrnateRulerBar(dl, ImVec2(rulerX0, rulerY0), ImVec2(rulerX1, rulerY1),
                                                            co > 0 ? std::clamp(cf, 0.0f, 1.0f) : 0.0f,
                                                            goldU32, g_scale, false);

                        const float leftClipMaxX = std::max(textX + 20.0f * g_scale, rulerX0 - 16.0f * g_scale);
                        dl->PushClipRect(ImVec2(textX, p0.y), ImVec2(leftClipMaxX, p0.y + 38 * g_scale), true);
                        dl->AddText(ImVec2(textX, p0.y + 16 * g_scale), hov ? goldU32 : ImGui::ColorConvertFloat4ToU32(kText), TR(Checklist::CategoryName(cat)));
                        dl->PopClipRect();
                        dl->PushClipRect(ImVec2(textX, p0.y + 36 * g_scale), ImVec2(leftClipMaxX, p1.y), true);
                        dl->AddText(ImVec2(textX, p0.y + 40 * g_scale), ImGui::ColorConvertFloat4ToU32(kTextDim), TR(Checklist::CategorySubtitle(cat)));
                        dl->PopClipRect();

                        ImGui::PopID();
                        ImGui::Dummy(ImVec2(0, 5 * g_scale));
                    }
                }
                }
                ImGui::EndChild();
            }
            else
            {
                // Catalog / Category / MyCollection / History Search & Consolidated Toolbar
                const bool inSetsMode   = (s_ccNav == CcNavMode::Category && curCat == ChecklistCat::Gear && s_ccSub == -2);
                const bool inCraftMode  = (s_ccNav == CcNavMode::Category && curCat == ChecklistCat::Gear && s_ccSub == -3);
                const bool inMountsMode = (s_ccNav == CcNavMode::Category && curCat == ChecklistCat::MountsPets && s_ccSub == 0);
                const bool inPetsMode   = (s_ccNav == CcNavMode::Category && curCat == ChecklistCat::MountsPets && s_ccSub == 1);

                static int  s_craftStation = 0; // 0=All, 1=Forge, 2=Kuku, 3=Alchemy, 4=Carpentry
                static bool s_craftReadyOnly = false;
                static bool s_craftProfitOnly = false;
                const bool canCraftBrowse = (inCraftMode || (s_ccNav == CcNavMode::Category &&
                                            (curCat == ChecklistCat::Cooking || curCat == ChecklistCat::Housing)));

                int activeFilterCount = 0;
                if (s_onlyMissing != 0) ++activeFilterCount;
                if (!inSetsMode && !inMountsMode && !inPetsMode)
                {
                    if (s_onlyNearby != 0) ++activeFilterCount;
                    if (s_originFilter != 0) ++activeFilterCount;
                    if (opt.hideNoSourceItems && s_originFilter != 9) ++activeFilterCount;
                    if (s_tierFilter != 0) ++activeFilterCount;
                }
                if (canCraftBrowse)
                {
                    if (inCraftMode && s_craftStation != 0) ++activeFilterCount;
                    if (s_craftReadyOnly) ++activeFilterCount;
                    if (s_craftProfitOnly) ++activeFilterCount;
                }

                char fltBtnLbl[64];
                if (activeFilterCount > 0)
                    snprintf(fltBtnLbl, sizeof fltBtnLbl, "%s (%d)", TR("Filters"), activeFilterCount);
                else
                    snprintf(fltBtnLbl, sizeof fltBtnLbl, "%s", TR("Filters"));

                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImFont* ctrlFont = ImGui::GetFont();
                const float ctrlFontSz = ImGui::GetFontSize();
                const float ctrlH = 28.0f * g_scale;
                const float ctrlGap = 6.0f * g_scale;
                const float toggleGap = 5.0f * g_scale;
                const float spacingX = ImGui::GetStyle().ItemSpacing.x;

                const float fltTxtW = ctrlFont->CalcTextSizeA(ctrlFontSz, FLT_MAX, 0.0f, fltBtnLbl).x;
                const float fltBtnW = fltTxtW + 28.0f * g_scale;

                const char* sortNames[] = { TR("By name"), TR("Closest first"), TR("By tier"), TR("Most profitable") };
                const float sortW = 125.0f * g_scale;

                const char* gridLbl = TR("Grid");
                const char* listLbl = TR("List");
                const float gradeW = std::max(56.0f * g_scale, ctrlFont->CalcTextSizeA(ctrlFontSz, FLT_MAX, 0.0f, gridLbl).x + 18.0f * g_scale);
                const float listaW = std::max(56.0f * g_scale, ctrlFont->CalcTextSizeA(ctrlFontSz, FLT_MAX, 0.0f, listLbl).x + 18.0f * g_scale);
                const float toggleW = gradeW + toggleGap + listaW;
                const float searchW = std::max(140.0f * g_scale, ImGui::GetContentRegionAvail().x - fltBtnW - sortW - toggleW - ctrlGap * 3.0f);

                // 1. Search input over DrawObsidianSearchBar
                const bool wantCtrlF = ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false);
                const bool hasSearchText = (s_query[0] != 0);
                const float clearBtnW = hasSearchText ? 24.0f * g_scale : 0.0f;
                const float inputW = std::max(80.0f * g_scale, searchW - clearBtnW);
                const float padY = std::max(2.0f * g_scale, (ctrlH - ctrlFontSz) * 0.5f);

                dl->ChannelsSplit(2);
                dl->ChannelsSetCurrent(1);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(28.0f * g_scale, padY));
                ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
                ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(0, 0, 0, 0));
                ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(0, 0, 0, 0));
                ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
                ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(234, 227, 210, 255));         // #EAE3D2
                ImGui::PushStyleColor(ImGuiCol_TextDisabled, IM_COL32(136, 140, 150, 255)); // #888C96
                ImGui::SetNextItemWidth(inputW);
                if (wantCtrlF) ImGui::SetKeyboardFocusHere();
                ImGui::InputTextWithHint("##cc_search", TR("Search by name, class or tag..."), s_query, sizeof s_query);
                const bool searchFocused = ImGui::IsItemActive() || ImGui::IsItemFocused();
                const ImVec2 sbMin = ImGui::GetItemRectMin();
                const ImVec2 sbMax(sbMin.x + searchW, sbMin.y + ctrlH);
                ImGui::PopStyleColor(6);
                ImGui::PopStyleVar(3);

                if (hasSearchText)
                {
                    ImGui::SameLine(0.0f, 0.0f);
                    if (ImGui::InvisibleButton("##cc_search_clr", ImVec2(clearBtnW, ctrlH)))
                        s_query[0] = 0;
                    const bool clrHov = ImGui::IsItemHovered();
                    const ImVec2 cMin = ImGui::GetItemRectMin();
                    const ImVec2 cMax = ImGui::GetItemRectMax();
                    const float cx = std::floor((cMin.x + cMax.x) * 0.5f) + 0.5f;
                    const float cy = std::floor((cMin.y + cMax.y) * 0.5f) + 0.5f;
                    const float halfX = 3.5f * g_scale;
                    const ImU32 clrCol = clrHov ? IM_COL32(223, 196, 140, 255) : IM_COL32(142, 138, 130, 225);
                    const float xThick = std::max(1.2f, 1.4f * g_scale);
                    dl->AddLine(ImVec2(cx - halfX, cy - halfX), ImVec2(cx + halfX, cy + halfX), clrCol, xThick);
                    dl->AddLine(ImVec2(cx - halfX, cy + halfX), ImVec2(cx + halfX, cy - halfX), clrCol, xThick);
                }

                dl->ChannelsSetCurrent(0);
                ml::ui::Widgets::DrawObsidianSearchBar(dl, sbMin, sbMax, searchFocused, g_scale);
                dl->ChannelsMerge();

                // 2. Filters button
                ImGui::SameLine(0.0f, ctrlGap);
                const bool fltOpen = ImGui::IsPopupOpen("##cc_filters_popup");
                if (ImGui::InvisibleButton("##cc_fltbtn", ImVec2(fltBtnW, ctrlH)))
                    ImGui::OpenPopup("##cc_filters_popup");
                const bool fltHov = ImGui::IsItemHovered();
                const ImVec2 fltP0 = ImGui::GetItemRectMin();
                const ImVec2 fltP1 = ImGui::GetItemRectMax();
                ml::ui::Widgets::DrawObsidianDoubleFrame(dl, fltP0, fltP1, fltHov || fltOpen || activeFilterCount > 0, g_scale);
                dl->AddText(ctrlFont, ctrlFontSz,
                            ImVec2(fltP0.x + 10.0f * g_scale, fltP0.y + (ctrlH - ctrlFontSz) * 0.5f),
                            (fltHov || fltOpen || activeFilterCount > 0) ? IM_COL32(223, 196, 140, 255) : IM_COL32(216, 200, 168, 255),
                            fltBtnLbl);
                {
                    const float cx = fltP1.x - 11.0f * g_scale;
                    const float cy = (fltP0.y + fltP1.y) * 0.5f;
                    const float sz = 3.2f * g_scale;
                    dl->AddTriangleFilled(ImVec2(cx - sz, cy - sz * 0.45f),
                                          ImVec2(cx + sz, cy - sz * 0.45f),
                                          ImVec2(cx, cy + sz * 0.65f),
                                          IM_COL32(200, 185, 155, 255));
                }

                // 3. Sort dropdown
                ImGui::SameLine(0.0f, ctrlGap);
                const bool sortOpen = ImGui::IsPopupOpen("##cc_sort_popup");
                if (ImGui::InvisibleButton("##cc_sort_btn", ImVec2(sortW, ctrlH)))
                    ImGui::OpenPopup("##cc_sort_popup");
                const bool sortHov = ImGui::IsItemHovered();
                const ImVec2 sortP0 = ImGui::GetItemRectMin();
                const ImVec2 sortP1 = ImGui::GetItemRectMax();
                ml::ui::Widgets::DrawObsidianDoubleFrame(dl, sortP0, sortP1, sortHov || sortOpen, g_scale);
                {
                    const char* curSortRaw = sortNames[std::clamp(s_sortMode, 0, 3)];
                    char curSortFit[64];
                    bool sortTrunc = false;
                    FitCardLabelBuf(ctrlFont, ctrlFontSz, curSortRaw, std::max(24.0f * g_scale, sortW - 26.0f * g_scale), curSortFit, sizeof curSortFit, &sortTrunc);
                    dl->AddText(ctrlFont, ctrlFontSz,
                                ImVec2(sortP0.x + 10.0f * g_scale, sortP0.y + (ctrlH - ctrlFontSz) * 0.5f),
                                IM_COL32(216, 200, 168, 255), curSortFit);
                    if (sortHov && sortTrunc)
                        ImGui::SetTooltip("%s", curSortRaw);

                    const float cx = sortP1.x - 12.0f * g_scale;
                    const float cy = (sortP0.y + sortP1.y) * 0.5f;
                    const float sz = 3.5f * g_scale;
                    dl->AddTriangleFilled(ImVec2(cx - sz, cy - sz * 0.45f),
                                          ImVec2(cx + sz, cy - sz * 0.45f),
                                          ImVec2(cx, cy + sz * 0.65f),
                                          IM_COL32(200, 185, 155, 255));
                }

                ImGui::SetNextWindowPos(ImVec2(sortP0.x, sortP1.y + 3.0f * g_scale), ImGuiCond_Appearing);
                ImGui::SetNextWindowSizeConstraints(ImVec2(std::max(sortW, 156.0f * g_scale), 0.0f), ImVec2(240.0f * g_scale, 220.0f * g_scale));
                ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f * g_scale);
                ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 2.0f * g_scale);
                ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(19, 22, 29, 252)); // #13161D
                ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(138, 109, 59, 255)); // #8A6D3B
                if (ImGui::BeginPopup("##cc_sort_popup"))
                {
                    for (int si = 0; si < 4; ++si)
                    {
                        const bool isSel = (s_sortMode == si);
                        ImGui::PushStyleColor(ImGuiCol_Text, isSel ? IM_COL32(223, 196, 140, 255) : IM_COL32(234, 227, 210, 255));
                        if (ImGui::Selectable(sortNames[si], isSel))
                            s_sortMode = si;
                        ImGui::PopStyleColor();
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopStyleColor(2);
                ImGui::PopStyleVar(2);

                // 4. Grid / List toggle buttons
                ImGui::SameLine(0.0f, ctrlGap);
                const bool gridMode = (opt.listStyle == 0);
                if (ImGui::InvisibleButton("##cc_view_grid", ImVec2(gradeW, ctrlH))) { opt.listStyle = 0; optChanged = true; }
                {
                    const bool gHov = ImGui::IsItemHovered();
                    const ImVec2 gP0 = ImGui::GetItemRectMin();
                    const ImVec2 gP1 = ImGui::GetItemRectMax();
                    ml::ui::Widgets::DrawObsidianGoldActionButton(dl, gP0, gP1, gridMode, gHov, g_scale);
                    const ImVec2 gSz = ctrlFont->CalcTextSizeA(ctrlFontSz, FLT_MAX, 0.0f, gridLbl);
                    const ImU32 gCol = gridMode ? IM_COL32(20, 17, 12, 255)
                                                : (gHov ? IM_COL32(234, 227, 210, 255) : IM_COL32(184, 176, 160, 255));
                    dl->AddText(ctrlFont, ctrlFontSz,
                                ImVec2(gP0.x + (gradeW - gSz.x) * 0.5f, gP0.y + (ctrlH - gSz.y) * 0.5f),
                                gCol, gridLbl);
                }

                ImGui::SameLine(0.0f, toggleGap);
                if (ImGui::InvisibleButton("##cc_view_list", ImVec2(listaW, ctrlH))) { opt.listStyle = 1; optChanged = true; }
                {
                    const bool lHov = ImGui::IsItemHovered();
                    const ImVec2 lP0 = ImGui::GetItemRectMin();
                    const ImVec2 lP1 = ImGui::GetItemRectMax();
                    ml::ui::Widgets::DrawObsidianGoldActionButton(dl, lP0, lP1, !gridMode, lHov, g_scale);
                    const ImVec2 lSz = ctrlFont->CalcTextSizeA(ctrlFontSz, FLT_MAX, 0.0f, listLbl);
                    const ImU32 lCol = !gridMode ? IM_COL32(20, 17, 12, 255)
                                                 : (lHov ? IM_COL32(234, 227, 210, 255) : IM_COL32(184, 176, 160, 255));
                    dl->AddText(ctrlFont, ctrlFontSz,
                                ImVec2(lP0.x + (listaW - lSz.x) * 0.5f, lP0.y + (ctrlH - lSz.y) * 0.5f),
                                lCol, listLbl);
                }

                const char* orgNames[] = { TR("All sources"), TR("Shops"), TR("Chests & World"), TR("Drops"), TR("Quests"),
                                           TR("Crafting"), TR("NPCs & Rewards"), TR("World activities"), TR("Other sources"), TR("No source listed") };
                static const char* kStations[5] = { "All stations", "Forge / Anvil", "Kuku Pot", "Alchemy Cauldron", "Carpentry Bench" };
                struct TierPill { int code; const char* lbl; ImU32 col; };
                static const TierPill kTierPills[] = {
                    { 0,  "All tiers", IM_COL32(216, 185, 121, 255) },
                    { 1,  "Tier 1",    IM_COL32(154, 150, 142, 255) },
                    { 2,  "Tier 2",    IM_COL32(110, 184, 138, 255) },
                    { 3,  "Tier 3",    IM_COL32( 94, 164, 226, 255) },
                    { 4,  "Tier 4",    IM_COL32(182, 130, 224, 255) },
                    { 5,  "Tier 5",    IM_COL32(216, 185, 121, 255) },
                    { -1, "Tier 3+",   IM_COL32( 94, 164, 226, 255) },
                };

                bool forceNearRefresh = false;
                const bool hasTransientFilter = (s_query[0] != 0 || s_onlyMissing != 0 ||
                                           (!inSetsMode && !inMountsMode && !inPetsMode && (s_onlyNearby != 0 || s_originFilter != 0 || s_tierFilter != 0)) ||
                                           (canCraftBrowse && ((inCraftMode && s_craftStation != 0) || s_craftReadyOnly || s_craftProfitOnly)));
                const bool hasHideNoSrcChip = (!inSetsMode && !inMountsMode && !inPetsMode && opt.hideNoSourceItems && s_originFilter != 9);
                const bool hasAnyFilter = hasTransientFilter || hasHideNoSrcChip;
                auto clearAllFilters = [&]() {
                    s_query[0] = 0;
                    s_onlyMissing = 0;
                    s_onlyNearby = 0;
                    s_originFilter = 0;
                    s_tierFilter = 0;
                    s_craftStation = 0;
                    s_craftReadyOnly = false;
                    s_craftProfitOnly = false;
                };
                if (hasTransientFilter && !ImGui::GetIO().WantTextInput && g_rebindTarget < 0 && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                    clearAllFilters();

                const ImU32 chipGold = ImGui::ColorConvertFloat4ToU32(kGold);

                // Secondary filters popover
                ImGui::SetNextWindowPos(ImVec2(fltP0.x, fltP1.y + 3.0f * g_scale), ImGuiCond_Appearing);
                ImGui::SetNextWindowSizeConstraints(ImVec2(320.0f * g_scale, 0.0f), ImVec2(420.0f * g_scale, 520.0f * g_scale));
                ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f * g_scale);
                ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 2.0f * g_scale);
                ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(19, 22, 29, 252)); // #13161D
                ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(138, 109, 59, 255)); // #8A6D3B
                if (ImGui::BeginPopup("##cc_filters_popup"))
                {
                    if (ml::ui::Widgets::FilterChip(TR("Only missing"), s_onlyMissing != 0, chipGold, g_scale, 10.0f, 4.0f))
                        s_onlyMissing = !s_onlyMissing;
                    if (!inSetsMode && !inMountsMode && !inPetsMode)
                    {
                        ImGui::SameLine();
                        if (ml::ui::Widgets::FilterChip(TR("Nearby only"), s_onlyNearby != 0, chipGold, g_scale, 10.0f, 4.0f))
                            s_onlyNearby = !s_onlyNearby;
                    }
                    if ((s_onlyNearby || s_sortMode == 1) && !inSetsMode)
                    {
                        ImGui::SameLine();
                        if (PrettyButton(TR("Refresh"), false, nullptr, 10.0f, 4.0f, 3.0f)) forceNearRefresh = true;
                    }

                    if (!inSetsMode && !inMountsMode && !inPetsMode)
                    {
                        ImGui::Dummy(ImVec2(0, 4.0f * g_scale));
                        ImGui::TextDisabled("%s", TR("Source"));
                        ImGui::SetNextItemWidth(260.0f * g_scale);
                        ImGui::Combo("##cc_origin", &s_originFilter, orgNames, 10);
                        ImGui::Dummy(ImVec2(0, 3.0f * g_scale));
                        if (ml::ui::Widgets::FilterChip(TR("Hide items with no source listed"), opt.hideNoSourceItems, chipGold, g_scale, 10.0f, 4.0f))
                        {
                            opt.hideNoSourceItems = !opt.hideNoSourceItems;
                            optChanged = true;
                        }
                        if (ImGui::IsItemHovered())
                        {
                            ImGui::BeginTooltip();
                            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
                            ImGui::TextUnformatted(TR("Hides items without an obtainment source listed. Selecting 'No source listed' in Source temporarily overrides this filter."));
                            ImGui::PopTextWrapPos();
                            ImGui::EndTooltip();
                        }

                        ImGui::Dummy(ImVec2(0, 4.0f * g_scale));
                        ImGui::TextDisabled("%s", TR("Tier"));
                        const float popMaxX = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
                        for (size_t ti = 0; ti < sizeof(kTierPills) / sizeof(kTierPills[0]); ++ti)
                        {
                            const auto& tp = kTierPills[ti];
                            const char* tLbl = TR(tp.lbl);
                            if (ti > 0)
                            {
                                const ImVec2 ts = ImGui::CalcTextSize(tLbl);
                                if (ImGui::GetItemRectMax().x + ts.x + 22.0f * g_scale + spacingX < popMaxX)
                                    ImGui::SameLine(0.0f, 5.0f * g_scale);
                            }
                            const bool act = (s_tierFilter == tp.code);
                            ImGui::PushID(static_cast<int>(ti) + 6700);
                            if (ml::ui::Widgets::FilterChip(tLbl, act, tp.col, g_scale, 9.0f, 3.5f))
                                s_tierFilter = (s_tierFilter == tp.code && tp.code != 0) ? 0 : tp.code;
                            ImGui::PopID();
                        }
                    }

                    if (canCraftBrowse)
                    {
                        ImGui::Dummy(ImVec2(0, 4.0f * g_scale));
                        if (inCraftMode)
                        {
                            ImGui::TextDisabled("%s", TR("Crafting station"));
                            const float popMaxX = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
                            for (int si = 0; si < 5; ++si)
                            {
                                char stLbl[48];
                                snprintf(stLbl, sizeof stLbl, "%s##cst%d", TR(kStations[si]), si);
                                if (si > 0)
                                {
                                    const char* h = strstr(stLbl, "##");
                                    const ImVec2 ts = h ? ImGui::CalcTextSize(stLbl, h) : ImGui::CalcTextSize(stLbl);
                                    if (ImGui::GetItemRectMax().x + ts.x + 24.0f * g_scale + spacingX < popMaxX)
                                        ImGui::SameLine(0.0f, 5.0f * g_scale);
                                }
                                if (PrettyButton(stLbl, s_craftStation == si, nullptr, 10.0f, 4.0f, 4.0f))
                                    s_craftStation = si;
                            }
                            ImGui::Dummy(ImVec2(0, 4.0f * g_scale));
                        }
                        const ImVec4 rdyCol(0.16f, 0.44f, 0.25f, 0.98f);
                        if (PrettyButton(TR("Ready to craft"), s_craftReadyOnly, s_craftReadyOnly ? &rdyCol : nullptr, 10.0f, 4.0f, 4.0f))
                            s_craftReadyOnly = !s_craftReadyOnly;
                        ImGui::SameLine();
                        const ImVec4 profCol(0.48f, 0.34f, 0.12f, 0.98f);
                        if (PrettyButton(TR("Profitable only"), s_craftProfitOnly, s_craftProfitOnly ? &profCol : nullptr, 10.0f, 4.0f, 4.0f))
                            s_craftProfitOnly = !s_craftProfitOnly;
                    }

                    if (hasAnyFilter)
                    {
                        ImGui::Dummy(ImVec2(0, 6.0f * g_scale));
                        const ImVec4 clrBg(0.42f, 0.14f, 0.14f, 0.94f);
                        if (PrettyButton(TR("Clear"), false, &clrBg, 10.0f, 4.0f, 3.0f))
                            clearAllFilters();
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopStyleColor(2);
                ImGui::PopStyleVar(2);

                // Active filters: at most 1 row of removable chips (e.g. "Tier 4 x")
                if (hasAnyFilter)
                {
                    const float rowMaxX = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
                    const char* clrLbl = TR("Clear");
                    const float clrReserve = ImGui::CalcTextSize(clrLbl).x + 28.0f * g_scale;
                    bool firstChip = true;
                    auto tryActiveChip = [&](const char* uid, const char* txt, ImU32 col) -> bool {
                        char chipLbl[96];
                        snprintf(chipLbl, sizeof chipLbl, "%s  x##%s", txt, uid);
                        const char* h = strstr(chipLbl, "##");
                        const float cw = (h ? ImGui::CalcTextSize(chipLbl, h).x : ImGui::CalcTextSize(chipLbl).x) + 18.0f * g_scale;
                        const float nextX = firstChip ? ImGui::GetCursorScreenPos().x : (ImGui::GetItemRectMax().x + spacingX);
                        if (!firstChip && nextX + cw + clrReserve > rowMaxX)
                            return false;
                        if (!firstChip) ImGui::SameLine(0.0f, 5.0f * g_scale);
                        firstChip = false;
                        return ml::ui::Widgets::FilterChip(chipLbl, true, col, g_scale, 9.0f, 3.0f);
                    };

                    if (s_query[0] != 0)
                    {
                        char qChip[80];
                        snprintf(qChip, sizeof qChip, "\"%s\"", s_query);
                        if (tryActiveChip("act_q", qChip, chipGold)) s_query[0] = 0;
                    }
                    if (s_onlyMissing != 0)
                    {
                        if (tryActiveChip("act_miss", TR("Only missing"), chipGold)) s_onlyMissing = 0;
                    }
                    if (!inSetsMode && !inMountsMode && !inPetsMode)
                    {
                        if (s_onlyNearby != 0)
                        {
                            if (tryActiveChip("act_near", TR("Nearby only"), chipGold)) s_onlyNearby = 0;
                        }
                        if (s_originFilter != 0 && s_originFilter < 10)
                        {
                            if (tryActiveChip("act_org", orgNames[s_originFilter], chipGold)) s_originFilter = 0;
                        }
                        if (opt.hideNoSourceItems && s_originFilter != 9)
                        {
                            if (tryActiveChip("act_hns", TR("Hide items with no source listed"), chipGold))
                            {
                                opt.hideNoSourceItems = false;
                                optChanged = true;
                            }
                        }
                        if (s_tierFilter != 0)
                        {
                            const char* tName = TR("Tier");
                            ImU32 tCol = chipGold;
                            for (const auto& tp : kTierPills)
                                if (tp.code == s_tierFilter) { tName = TR(tp.lbl); tCol = tp.col; break; }
                            if (tryActiveChip("act_tier", tName, tCol)) s_tierFilter = 0;
                        }
                    }
                    if (canCraftBrowse)
                    {
                        if (inCraftMode && s_craftStation != 0 && s_craftStation < 5)
                        {
                            if (tryActiveChip("act_st", TR(kStations[s_craftStation]), chipGold)) s_craftStation = 0;
                        }
                        if (s_craftReadyOnly)
                        {
                            if (tryActiveChip("act_rdy", TR("Ready to craft"), IM_COL32(94, 156, 118, 255))) s_craftReadyOnly = false;
                        }
                        if (s_craftProfitOnly)
                        {
                            if (tryActiveChip("act_prof", TR("Profitable only"), chipGold)) s_craftProfitOnly = false;
                        }
                    }

                    if (hasTransientFilter)
                    {
                        if (!firstChip) ImGui::SameLine(0.0f, 6.0f * g_scale);
                        const ImVec4 clrBg(0.42f, 0.14f, 0.14f, 0.94f);
                        if (PrettyButton(clrLbl, false, &clrBg, 9.0f, 3.0f, 3.0f))
                            clearAllFilters();
                    }
                }

                // Pet type tabs right below when browsing Pets (Todos, Caes, Gatos, Aves, Outros)
                if (inPetsMode)
                {
                    const auto& allPets = Checklist::Pets();
                    static size_t s_petCountCacheSize = SIZE_MAX;
                    static int    s_petTypeCounts[5] = {};
                    if (s_petCountCacheSize != allPets.size())
                    {
                        s_petTypeCounts[0] = static_cast<int>(allPets.size());
                        s_petTypeCounts[1] = s_petTypeCounts[2] = s_petTypeCounts[3] = s_petTypeCounts[4] = 0;
                        for (const auto& p : allPets)
                        {
                            if (p.category == "dog") ++s_petTypeCounts[1];
                            else if (p.category == "cat") ++s_petTypeCounts[2];
                            else if (p.category == "bird") ++s_petTypeCounts[3];
                            else ++s_petTypeCounts[4];
                        }
                        s_petCountCacheSize = allPets.size();
                    }
                    static const char* kPetTabs[5] = { "All", "Dogs", "Cats", "Birds", "Others" };
                    for (int pt = 0; pt < 5; ++pt)
                    {
                        if (pt > 0) ImGui::SameLine();
                        char ptLbl[48];
                        snprintf(ptLbl, sizeof ptLbl, "%s  %d##ptab%d", TR(kPetTabs[pt]), s_petTypeCounts[pt], pt);
                        if (PrettyButton(ptLbl, s_ccPetFilter == pt, nullptr, 12.0f, 5.0f, 12.0f))
                            s_ccPetFilter = pt;
                    }
                }
                if (optChanged) MapPins::SetOptions(opt);

                static char        s_cachedRawQuery[128] = "";
                static bool        s_cachedQueryInit     = false;
                static std::string s_cachedQueryLower;
                if (!s_cachedQueryInit || std::strcmp(s_cachedRawQuery, s_query) != 0)
                {
                    snprintf(s_cachedRawQuery, sizeof s_cachedRawQuery, "%s", s_query);
                    s_cachedQueryLower = Lower(s_query);
                    s_cachedQueryInit = true;
                }
                const std::string& q = s_cachedQueryLower;
                const uint64_t curVer = Checklist::Version();
                const char* curLangCStr = Text::Language() ? Text::Language() : "";

                // Dedicated views for: (1) Complete Armor Sets, (2) Real Mounts, (3) Adoptable Pets
                if (inSetsMode)
                {
                    struct SetViewRow { const Checklist::ItemSetEntry* set; int ownedCnt; int totalCnt; float pct; int maxTier; };
                    static std::vector<SetViewRow> s_cachedSetRows;
                    static uint64_t    s_setsVer  = UINT64_MAX;
                    static int         s_setsMiss = -1;
                    static int         s_setsSort = -1;
                    static std::string s_setsQuery;
                    static char        s_setsLang[32] = "";
                    static size_t      s_setsCount = SIZE_MAX;

                    const auto& sets = Checklist::ItemSets();
                    if (s_setsVer != curVer || s_setsMiss != s_onlyMissing || s_setsSort != s_sortMode ||
                        s_setsQuery != q || std::strcmp(s_setsLang, curLangCStr) != 0 || s_setsCount != sets.size())
                    {
                        s_setsVer   = curVer;
                        s_setsMiss  = s_onlyMissing;
                        s_setsSort  = s_sortMode;
                        s_setsQuery = q;
                        snprintf(s_setsLang, sizeof s_setsLang, "%s", curLangCStr);
                        s_setsCount = sets.size();

                        s_cachedSetRows.clear();
                        s_cachedSetRows.reserve(sets.size());
                        for (const auto& s : sets)
                        {
                            int ownCnt = 0, mTier = 0;
                            bool qMatch = q.empty() || Contains(s.setKey, q) || Contains(SetDisplayName(s), q) || (IsPtLang() && Contains(s.namePtBr, q));
                            for (uint32_t pk : s.itemKeys)
                            {
                                if (Checklist::IsOwned(pk)) ++ownCnt;
                                if (const Item* pi = ItemDb::Find(pk))
                                {
                                    if (pi->tier > mTier) mTier = pi->tier;
                                    if (!qMatch && (Contains(pi->name, q) || Contains(ItemDisplayName(pi), q) || (IsPtLang() && Contains(Checklist::PtBrName(pk), q)))) qMatch = true;
                                }
                            }
                            if (!qMatch) continue;
                            const int tot = static_cast<int>(s.itemKeys.size());
                            if (s_onlyMissing && ownCnt >= tot) continue;
                            s_cachedSetRows.push_back({ &s, ownCnt, tot, tot > 0 ? static_cast<float>(ownCnt) / static_cast<float>(tot) : 0.0f, mTier });
                        }
                        std::sort(s_cachedSetRows.begin(), s_cachedSetRows.end(), [&](const SetViewRow& a, const SetViewRow& b) {
                            if (s_sortMode == 2 && a.maxTier != b.maxTier) return a.maxTier > b.maxTier;
                            if (s_sortMode == 1 && a.pct != b.pct) return a.pct > b.pct;
                            return _stricmp(SetDisplayName(*a.set).c_str(), SetDisplayName(*b.set).c_str()) < 0;
                        });
                    }
                    const std::vector<SetViewRow>& srows = s_cachedSetRows;
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * g_scale));
                    if (ImGui::BeginChild("##cc_sets_scroll", ImVec2(0, 0), ImGuiChildFlags_None))
                    {
                        ImDrawList* sdl = ImGui::GetWindowDrawList();
                        int scrollTargetIndex = -1;
                        if (s_ccScrollToSet)
                        {
                            for (int i = 0; i < static_cast<int>(srows.size()); ++i)
                                if (srows[i].set->setKey == s_ccSelSetKey) { scrollTargetIndex = i; break; }
                        }
                        if (opt.listStyle == 0)
                        {
                            const float gap = 15.0f * g_scale;
                            const float availW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
                            const float outerPad = 14.0f * g_scale;
                            const float usableW = std::max(1.0f, availW - 2.0f * outerPad);
                            const float minCardW = 202.0f * g_scale * g_cardScale;
                            const int cols = std::max(1, static_cast<int>((usableW + gap) / (minCardW + gap)));
                            const float tileW = std::max(80.0f * g_scale, (usableW - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols));
                            const float tileH = tileW * 1.24f;
                            const float topH = 30.0f * g_scale;
                            const float footerH = 58.0f * g_scale;
                            const float pGap = 6.0f * g_scale;
                            const float ps = std::min((tileW - 24.0f * g_scale - pGap * 2.0f) / 3.0f,
                                                      (tileH - topH - footerH - 18.0f * g_scale - pGap) / 2.0f);
                            const float gridW = 3.0f * ps + 2.0f * pGap;
                            const float gridH = 2.0f * ps + pGap;
                            const int totalRows = (static_cast<int>(srows.size()) + cols - 1) / cols;
                            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, gap));
                            ImGuiListClipper clipper;
                            clipper.Begin(totalRows, tileH + gap);
                            if (scrollTargetIndex >= 0)
                                clipper.IncludeItemByIndex(scrollTargetIndex / cols);
                            while (clipper.Step())
                            {
                                for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r)
                                {
                                    for (int col = 0; col < cols; ++col)
                                    {
                                        const int si = r * cols + col;
                                        if (si >= static_cast<int>(srows.size())) break;
                                        const auto& sr = srows[si];
                                        const bool sSel = (s_ccSelSetKey == sr.set->setKey);
                                        const bool sDone = (sr.ownedCnt >= sr.totalCnt);
                                        if (col > 0) ImGui::SameLine(0.0f, gap);
                                        ImGui::PushID(static_cast<int>(90000 + si));
                                        const ImVec2 p0 = ImGui::GetCursorScreenPos();
                                        const ImVec2 p1(p0.x + tileW, p0.y + tileH);
                                        if (ImGui::InvisibleButton("##setcard", ImVec2(tileW, tileH)))
                                        {
                                            s_ccSelSetKey = sr.set->setKey;
                                            s_ccSetFocusItemKey = 0;
                                            s_ccSelKey = 0;
                                            s_ccDetailScroll = true;
                                        }
                                        if (s_ccScrollToSet && scrollTargetIndex == si)
                                        {
                                            ImGui::SetScrollHereY(0.5f);
                                            s_ccScrollToSet = false;
                                        }
                                        const bool hov = ImGui::IsItemHovered();
                                        const ImU32 setTc = sr.maxTier > 0 ? TierColor(sr.maxTier) : ImGui::ColorConvertFloat4ToU32(kGoldDim);
                                        const ImU32 setFrameTc = sDone ? IM_COL32(74, 198, 125, 225) : setTc;
                                        ml::ui::Widgets::DrawTexturedRarityCardBg(sdl, p0, p1, setTc, ml::ui::Sigil::Armor, g_scale, sDone, false);
                                        if (hov && !sSel)
                                            sdl->AddRectFilled(p0, p1, IM_COL32(230, 209, 171, 10), 3.5f * g_scale);
                                        ml::ui::Widgets::DrawTexturedRarityCardFrame(sdl, p0, p1, setFrameTc, g_scale, false);
                                        if (sSel)
                                            sdl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(kGold), 3.5f * g_scale, 0, 2.0f * g_scale);
                                        else if (hov)
                                            sdl->AddRect(p0, p1, setFrameTc, 3.5f * g_scale, 0, 1.5f * g_scale);

                                        float tbRight = p0.x + 8.0f * g_scale;
                                        if (sr.maxTier > 0)
                                        {
                                            char topBadge[16];
                                            snprintf(topBadge, sizeof topBadge, "T%d", sr.maxTier);
                                            const ImVec2 tbs = ImGui::CalcTextSize(topBadge);
                                            const ImVec2 tb0(p0.x + 8.0f * g_scale, p0.y + 7.0f * g_scale);
                                            const ImVec2 tb1(tb0.x + tbs.x + 10.0f * g_scale, tb0.y + tbs.y + 4.0f * g_scale);
                                            sdl->AddRectFilled(tb0, tb1, IM_COL32(12, 10, 9, 215), 5.0f);
                                            sdl->AddRect(tb0, tb1, TierTintAlpha(sr.maxTier, 175), 5.0f, 0, 1.0f);
                                            sdl->AddText(ImVec2(tb0.x + 5.0f * g_scale, tb0.y + 2.0f * g_scale), TierColor(sr.maxTier), topBadge);
                                            tbRight = tb1.x;
                                        }
                                        {
                                            char progTxt[32];
                                            snprintf(progTxt, sizeof progTxt, "%d/%d \xC2\xB7 %.0f%%", sr.ownedCnt, sr.totalCnt, sr.pct * 100.0f);
                                            const ImVec2 pts = ImGui::CalcTextSize(progTxt);
                                            const float pbW = pts.x + 10.0f * g_scale;
                                            const float pbX = std::max(tbRight + 6.0f * g_scale, p0.x + (tileW - pbW) * 0.5f);
                                            const ImVec2 pb0(pbX, p0.y + 7.0f * g_scale);
                                            const ImVec2 pb1(pb0.x + pbW, p0.y + 7.0f * g_scale + pts.y + 4.0f * g_scale);
                                            sdl->AddRectFilled(pb0, pb1, IM_COL32(12, 10, 9, 215), 5.0f);
                                            sdl->AddRect(pb0, pb1, sDone ? IM_COL32(74, 198, 125, 200) : IM_COL32(134, 118, 91, 145), 5.0f, 0, 1.0f);
                                            sdl->AddText(ImVec2(pb0.x + 5.0f * g_scale, pb0.y + 2.0f * g_scale),
                                                         ImGui::ColorConvertFloat4ToU32(sDone ? kGood : kGoldDim), progTxt);
                                        }

                                        const ImVec2 mouse = ImGui::GetIO().MousePos;
                                        const bool clickedSet = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
                                        const float gx0 = p0.x + (tileW - gridW) * 0.5f;
                                        const float gy0 = p0.y + topH + std::max(6.0f * g_scale, ((tileH - topH - footerH) - gridH) * 0.5f);
                                        bool anyPieceHov = false;
                                        for (size_t pi = 0; pi < sr.set->itemKeys.size() && pi < 6; ++pi)
                                        {
                                            const uint32_t pk = sr.set->itemKeys[pi];
                                            const Item* pit = ItemDb::Find(pk);
                                            const bool pOwned = Checklist::IsOwned(pk);
                                            const bool pSpoil = (opt.noSpoilers && !pOwned);
                                            const size_t pc = pi % 3;
                                            const size_t pr = pi / 3;
                                            const ImVec2 tp0(gx0 + pc * (ps + pGap), gy0 + pr * (ps + pGap));
                                            const ImVec2 tp1(tp0.x + ps, tp0.y + ps);
                                            const bool pHov = (mouse.x >= tp0.x && mouse.x <= tp1.x && mouse.y >= tp0.y && mouse.y <= tp1.y);
                                            sdl->AddRectFilled(tp0, tp1, IM_COL32(14, 12, 11, 240), 5.0f);
                                            DrawKeyVisual(sdl, ImVec2(tp0.x + 2, tp0.y + 2), ImVec2(tp1.x - 2, tp1.y - 2), pk,
                                                          ChecklistCat::Gear, pOwned ? ImGui::ColorConvertFloat4ToU32(kGold) : TierColor(pit ? pit->tier : 0),
                                                          pit, true, pOwned, 4.0f, 1.0f, pSpoil);
                                            sdl->AddRect(tp0, tp1, pHov ? ImGui::ColorConvertFloat4ToU32(kGold)
                                                                        : (pOwned ? IM_COL32(72, 200, 115, 220) : IM_COL32(62, 52, 40, 155)),
                                                         5.0f, 0, pHov ? 1.8f : 1.1f);
                                            DrawCheckBadge(sdl, ImVec2(tp1.x - 6.0f * g_scale, tp0.y + 6.0f * g_scale), 5.5f * g_scale, pOwned, false);
                                            if (pHov && pit)
                                            {
                                                anyPieceHov = true;
                                                if (clickedSet) { s_ccSelKey = pk; s_ccSelSetKey.clear(); s_ccDetailScroll = true; }
                                                if (ImGui::BeginItemTooltip())
                                                {
                                                    ImGui::TextColored(pOwned ? kGood : kGold, "%s", pSpoil ? "???" : ItemDisplayName(pit));
                                                    ImGui::EndTooltip();
                                                }
                                            }
                                        }

                                        const ImVec2 f0(p0.x + 2, p1.y - footerH), f1(p1.x - 2, p1.y - 2);
                                        sdl->AddRectFilledMultiColor(f0, f1, IM_COL32(14, 13, 14, 195), IM_COL32(14, 13, 14, 195),
                                                                     IM_COL32(12, 11, 12, 244), IM_COL32(12, 11, 12, 244));
                                        const float barW = std::max(0.0f, (f1.x - f0.x) * std::clamp(sr.pct, 0.0f, 1.0f));
                                        sdl->AddRectFilled(ImVec2(f0.x, f0.y), ImVec2(f1.x, f0.y + 2.0f * g_scale), IM_COL32(55, 45, 34, 150));
                                        if (barW > 0.0f)
                                            sdl->AddRectFilled(ImVec2(f0.x, f0.y), ImVec2(f0.x + barW, f0.y + 2.0f * g_scale),
                                                               sDone ? IM_COL32(84, 215, 128, 255) : ImGui::ColorConvertFloat4ToU32(kGold));

                                        const std::string& sDispName = SetDisplayName(*sr.set);
                                        const std::string& sDispEff  = SetDisplayEffect(*sr.set);
                                        ImFont* sf = ImGui::GetFont();
                                        const float sfSz = ImGui::GetFontSize() * 0.90f;
                                        const float barH = 2.0f * g_scale;
                                        const float padX = 8.0f * g_scale;
                                        const float padY = 5.0f * g_scale;
                                        const float wrapW = std::max(24.0f * g_scale, (f1.x - f0.x) - padX * 2.0f);
                                        const ImVec2 wrappedSz = sf->CalcTextSizeA(sfSz, wrapW, wrapW, sDispName.c_str());
                                        const float innerTop = f0.y + barH + padY;
                                        const float innerH = std::max(sfSz, (f1.y - padY) - innerTop);
                                        const float txtY = innerTop + std::max(0.0f, (innerH - wrappedSz.y) * 0.5f);
                                        const float txtX = (wrappedSz.y <= sfSz * 1.35f)
                                            ? (f0.x + std::max(padX, ((f1.x - f0.x) - wrappedSz.x) * 0.5f))
                                            : (f0.x + padX);
                                        sdl->PushClipRect(ImVec2(f0.x + 4.0f * g_scale, f0.y + barH + 1.0f * g_scale), ImVec2(f1.x - 4.0f * g_scale, f1.y - 2.0f * g_scale), true);
                                        sdl->AddText(sf, sfSz, ImVec2(txtX, txtY),
                                                     ImGui::ColorConvertFloat4ToU32(sDone ? kGood : kText),
                                                     sDispName.c_str(), nullptr, wrapW);
                                        sdl->PopClipRect();

                                        if (hov && !anyPieceHov)
                                        {
                                            ImGui::BeginTooltip();
                                            ImGui::TextColored(sDone ? kGood : kGold, "%s (%d/%d)", sDispName.c_str(), sr.ownedCnt, sr.totalCnt);
                                            if (!sDispEff.empty())
                                            {
                                                const std::string eff = CleanGameKeyHints(sDispEff);
                                                ImGui::PushTextWrapPos(320.0f * g_scale);
                                                ImGui::TextDisabled("%s", eff.c_str());
                                                ImGui::PopTextWrapPos();
                                            }
                                            ImGui::EndTooltip();
                                        }
                                        ImGui::PopID();
                                    }
                                }
                            }
                            ImGui::PopStyleVar();
                        }
                        else
                        {
                        const float rowH = 92.0f * g_scale;
                        const float rowGap = 6.0f * g_scale;
                        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, rowGap));
                        ImGuiListClipper clipper;
                        clipper.Begin(static_cast<int>(srows.size()), rowH + rowGap);
                        if (scrollTargetIndex >= 0)
                            clipper.IncludeItemByIndex(scrollTargetIndex);
                        while (clipper.Step())
                        {
                        for (int si = clipper.DisplayStart; si < clipper.DisplayEnd; ++si)
                        {
                            const auto& sr = srows[si];
                            const bool sSel = (s_ccSelSetKey == sr.set->setKey);
                            const bool sDone = (sr.ownedCnt >= sr.totalCnt);
                            const ImVec2 p0 = ImGui::GetCursorScreenPos();
                            const ImVec2 p1(p0.x + ImGui::GetContentRegionAvail().x, p0.y + rowH);
                            ImGui::PushID(static_cast<int>(90000 + si));
                            if (ImGui::InvisibleButton("##setcard", ImVec2(p1.x - p0.x, rowH)))
                            {
                                s_ccSelSetKey = sr.set->setKey;
                                s_ccSetFocusItemKey = 0;
                                s_ccSelKey = 0;
                                s_ccDetailScroll = true;
                            }
                            if (s_ccScrollToSet && scrollTargetIndex == si)
                            {
                                ImGui::SetScrollHereY(0.5f);
                                s_ccScrollToSet = false;
                            }
                            const bool hov = ImGui::IsItemHovered();
                            const ImU32 setTc = sr.maxTier > 0 ? TierColor(sr.maxTier) : ImGui::ColorConvertFloat4ToU32(kGoldDim);
                            const ImU32 setFrameTc = sDone ? IM_COL32(74, 198, 125, 225) : setTc;
                            const ImU32 rowBg = (si & 1) ? IM_COL32(23, 26, 33, 245) : IM_COL32(19, 22, 29, 245); // #171A21 / #13161D
                            sdl->AddRectFilled(p0, p1, rowBg, 2.0f * g_scale);
                            if (hov && !sSel)
                                sdl->AddRectFilled(p0, p1, IM_COL32(230, 209, 171, 10), 2.0f * g_scale);
                            sdl->AddRect(ImVec2(std::floor(p0.x) + 0.5f, std::floor(p0.y) + 0.5f),
                                         ImVec2(std::floor(p1.x) - 0.5f, std::floor(p1.y) - 0.5f),
                                         sSel ? ImGui::ColorConvertFloat4ToU32(kGold)
                                              : (hov ? setFrameTc : IM_COL32(74, 56, 27, 225)), // #4A381B
                                         2.0f * g_scale, 0, sSel ? 1.8f * g_scale : 1.0f * g_scale);

                            const ImVec2 mouse = ImGui::GetIO().MousePos;
                            const bool clickedSet = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
                            const float ts = 46.0f * g_scale;
                            const float tgap = 7.0f * g_scale;
                            const float tx0 = p0.x + 12.0f * g_scale;
                            const float ty0 = p0.y + 34.0f * g_scale;
                            ImFont* setFont = ImGui::GetFont();
                            const float setFontSize = ImGui::GetFontSize();
                            char setName[160];
                            bool setNameTrunc = false;
                            const std::string& rowSetName = SetDisplayName(*sr.set);
                            FitCardLabelBuf(setFont, setFontSize, rowSetName.c_str(), p1.x - tx0 - 12.0f * g_scale, setName, sizeof setName, &setNameTrunc);
                            sdl->PushClipRect(ImVec2(tx0, p0.y + 2.0f * g_scale), ImVec2(p1.x - 8.0f * g_scale, p0.y + 31.0f * g_scale), true);
                            sdl->AddText(setFont, setFontSize, ImVec2(tx0, p0.y + 8.0f * g_scale), ImGui::ColorConvertFloat4ToU32(sDone ? kGood : kText), setName);
                            sdl->PopClipRect();
                            if (hov && setNameTrunc)
                            {
                                ImGui::BeginTooltip();
                                ImGui::TextUnformatted(rowSetName.c_str());
                                ImGui::EndTooltip();
                            }

                            for (size_t pi = 0; pi < sr.set->itemKeys.size() && pi < 6; ++pi)
                            {
                                const uint32_t pk = sr.set->itemKeys[pi];
                                const Item* pit = ItemDb::Find(pk);
                                const bool pOwned = Checklist::IsOwned(pk);
                                const bool pSpoil = (opt.noSpoilers && !pOwned);
                                const ImVec2 tp0(tx0 + pi * (ts + tgap), ty0);
                                const ImVec2 tp1(tp0.x + ts, tp0.y + ts);
                                const bool pHov = (mouse.x >= tp0.x && mouse.x <= tp1.x && mouse.y >= tp0.y && mouse.y <= tp1.y);
                                sdl->AddRectFilled(tp0, tp1, IM_COL32(14, 12, 11, 240), 5.0f);
                                DrawKeyVisual(sdl, ImVec2(tp0.x + 2, tp0.y + 2), ImVec2(tp1.x - 2, tp1.y - 2), pk,
                                              ChecklistCat::Gear, pOwned ? ImGui::ColorConvertFloat4ToU32(kGold) : TierColor(pit ? pit->tier : 0),
                                              pit, true, pOwned, 4.0f, 1.0f, pSpoil);
                                sdl->AddRect(tp0, tp1, pHov ? ImGui::ColorConvertFloat4ToU32(kGold)
                                                            : (pOwned ? IM_COL32(72, 200, 115, 220) : IM_COL32(62, 52, 40, 155)),
                                             5.0f, 0, pHov ? 1.8f : 1.1f);
                                DrawCheckBadge(sdl, ImVec2(tp1.x - 7 * g_scale, tp0.y + 7 * g_scale), 6.5f * g_scale, pOwned, false);
                                if (pHov && pit)
                                {
                                    if (clickedSet) { s_ccSelKey = pk; s_ccSelSetKey.clear(); s_ccDetailScroll = true; }
                                    if (ImGui::BeginItemTooltip())
                                    {
                                        ImGui::TextColored(pOwned ? kGood : kGold, "%s", pSpoil ? "???" : ItemDisplayName(pit));
                                        ImGui::EndTooltip();
                                    }
                                }
                            }

                            const float rightInfoX = tx0 + 6 * (ts + tgap) + 12.0f * g_scale;
                            const std::string& rowSetEff = SetDisplayEffect(*sr.set);
                            if (!rowSetEff.empty() && rightInfoX + 120 * g_scale < p1.x - 95 * g_scale)
                            {
                                sdl->PushClipRect(ImVec2(rightInfoX, p0.y + 2.0f * g_scale),
                                                  ImVec2(p1.x - 92.0f * g_scale, p1.y - 2.0f * g_scale), true);
                                const std::string rowEffect = CleanGameKeyHints(rowSetEff);
                                sdl->AddText(ImVec2(rightInfoX, ty0 + 14 * g_scale), ImGui::ColorConvertFloat4ToU32(kTextDim), rowEffect.c_str());
                                sdl->PopClipRect();
                            }

                            char cntTxt[24], pctTxt[16];
                            snprintf(cntTxt, sizeof cntTxt, "%d / %d", sr.ownedCnt, sr.totalCnt);
                            snprintf(pctTxt, sizeof pctTxt, "%.0f %%", sr.pct * 100.0f);
                            const ImVec2 rc(p1.x - 38 * g_scale, p0.y + rowH * 0.5f);
                            DrawArcRing(sdl, rc, 25 * g_scale, std::max(sr.pct, 0.01f), IM_COL32(55, 45, 34, 150),
                                        sDone ? IM_COL32(84, 215, 128, 255) : ImGui::ColorConvertFloat4ToU32(kGold), 3.2f * g_scale);
                            const ImVec2 ps = ImGui::CalcTextSize(pctTxt);
                            sdl->AddText(ImVec2(rc.x - ps.x * 0.5f, rc.y - ImGui::GetTextLineHeight() * 0.5f), ImGui::ColorConvertFloat4ToU32(kText), pctTxt);
                            const ImVec2 cs = ImGui::CalcTextSize(cntTxt);
                            sdl->AddText(ImVec2(rc.x - 36 * g_scale - cs.x, rc.y - ImGui::GetTextLineHeight() * 0.5f), ImGui::ColorConvertFloat4ToU32(kGoldDim), cntTxt);
                            ImGui::PopID();
                        }
                        }
                        ImGui::PopStyleVar();
                        }
                    }
                    ImGui::EndChild();
                }
                else if (inMountsMode || inPetsMode)
                {
                    struct EntRow { uint32_t key; std::string name; std::string sub; bool hasCoord; float x, z; };
                    static std::vector<EntRow> s_cachedEntRows;
                    static std::vector<EntRow> s_cachedNormalMounts;
                    static std::vector<EntRow> s_cachedLegendaryMounts;
                    static uint64_t    s_mpVer       = UINT64_MAX;
                    static bool        s_mpIsMounts  = false;
                    static int         s_mpMiss      = -1;
                    static int         s_mpSort      = -1;
                    static int         s_mpPetFilter = -1;
                    static std::string s_mpQuery;
                    static char        s_mpLang[32]  = "";
                    static bool        s_mpHadPos    = false;
                    static float       s_mpPx        = 0.0f;
                    static float       s_mpPz        = 0.0f;

                    const bool posSortMoved = (s_sortMode == 1 &&
                                               ((ls.hasPos != s_mpHadPos) ||
                                                (ls.hasPos && (std::fabs(ls.playerX - s_mpPx) > 1.0f || std::fabs(ls.playerZ - s_mpPz) > 1.0f))));
                    if (s_mpVer != curVer || s_mpIsMounts != inMountsMode || s_mpMiss != s_onlyMissing ||
                        s_mpSort != s_sortMode || s_mpPetFilter != s_ccPetFilter || s_mpQuery != q ||
                        std::strcmp(s_mpLang, curLangCStr) != 0 || posSortMoved)
                    {
                        s_mpVer       = curVer;
                        s_mpIsMounts  = inMountsMode;
                        s_mpMiss      = s_onlyMissing;
                        s_mpSort      = s_sortMode;
                        s_mpPetFilter = s_ccPetFilter;
                        s_mpQuery     = q;
                        snprintf(s_mpLang, sizeof s_mpLang, "%s", curLangCStr);
                        s_mpHadPos    = ls.hasPos;
                        s_mpPx        = ls.playerX;
                        s_mpPz        = ls.playerZ;

                        s_cachedEntRows.clear();
                        s_cachedNormalMounts.clear();
                        s_cachedLegendaryMounts.clear();

                        if (inMountsMode)
                        {
                            const bool isPt = IsPtLang();
                            const auto& mounts = Checklist::Mounts();
                            s_cachedEntRows.reserve(mounts.size());
                            for (const auto& m : mounts)
                            {
                                const bool owned = Checklist::IsOwned(m.synthKey);
                                if (s_onlyMissing && owned) continue;
                                const std::string mName = MountDisplayName(m);
                                const LocPack::MountLoc* ml = LocPack::FindMount(m.synthKey);
                                const std::string mFam = (ml && !ml->family.empty()) ? ml->family : (isPt ? m.familyPtBr : std::string());
                                if (!q.empty() && !Contains(mName, q) && !Contains(mFam, q) && !(isPt && (Contains(m.namePtBr, q) || Contains(m.familyPtBr, q)))) continue;
                                s_cachedEntRows.push_back({ m.synthKey, mName, mFam, m.hasCoord, m.x, m.z });
                            }
                        }
                        else
                        {
                            const bool isPt = IsPtLang();
                            static const char* kCatKey[5] = { "", "dog", "cat", "bird", "other" };
                            const auto& pets = Checklist::Pets();
                            s_cachedEntRows.reserve(pets.size());
                            for (const auto& p : pets)
                            {
                                if (s_ccPetFilter > 0 && p.category != kCatKey[s_ccPetFilter]) continue;
                                const bool owned = Checklist::IsOwned(p.synthKey);
                                if (s_onlyMissing && owned) continue;
                                const std::string pName = PetDisplayName(p);
                                const LocPack::PetLoc* pl = LocPack::FindPet(p.synthKey);
                                const std::string pReg = (pl && !pl->region.empty()) ? pl->region : (isPt ? p.regionPtBr : std::string());
                                if (!q.empty() && !Contains(pName, q) && !Contains(p.category, q) && !Contains(pReg, q) && !(isPt && (Contains(p.namePtBr, q) || Contains(p.regionPtBr, q)))) continue;
                                const char* catLbl = (p.category == "dog") ? TR("Dogs") : (p.category == "cat") ? TR("Cats") : (p.category == "bird") ? TR("Birds") : TR("Others");
                                char subBuf[160];
                                if (!pReg.empty())
                                    snprintf(subBuf, sizeof subBuf, "%s \xC2\xB7 %s", catLbl, pReg.c_str());
                                else
                                    snprintf(subBuf, sizeof subBuf, "%s", catLbl);
                                s_cachedEntRows.push_back({ p.synthKey, pName, subBuf, p.hasCoord, p.x, p.z });
                            }
                        }
                        std::sort(s_cachedEntRows.begin(), s_cachedEntRows.end(), [&](const EntRow& a, const EntRow& b) {
                            if (s_sortMode == 1 && ls.hasPos)
                            {
                                const float da = a.hasCoord ? hypotf(a.x - ls.playerX, a.z - ls.playerZ) : 1e9f;
                                const float db = b.hasCoord ? hypotf(b.x - ls.playerX, b.z - ls.playerZ) : 1e9f;
                                if (da != db) return da < db;
                            }
                            return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
                        });
                        if (inMountsMode)
                        {
                            for (const auto& row : s_cachedEntRows)
                            {
                                const auto* mount = Checklist::FindMount(row.key);
                                (mount && Checklist::IsLegendaryMount(*mount) ? s_cachedLegendaryMounts : s_cachedNormalMounts).push_back(row);
                            }
                        }
                    }
                    const std::vector<EntRow>& erows = s_cachedEntRows;
                    const std::vector<EntRow>& normalMountRows = s_cachedNormalMounts;
                    const std::vector<EntRow>& legendaryMountRows = s_cachedLegendaryMounts;
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * g_scale));
                    if (ImGui::BeginChild("##cc_mp_scroll", ImVec2(0, 0), ImGuiChildFlags_None))
                    {
                        ImDrawList* edl = ImGui::GetWindowDrawList();
                        auto drawEntityRows = [&](const std::vector<EntRow>& rows)
                        {
                        if (opt.listStyle == 0)
                        {
                            const float gap = 15.0f * g_scale;
                            const float availW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
                            const float outerPad = 14.0f * g_scale;
                            const float usableW = std::max(1.0f, availW - 2.0f * outerPad);
                            const float minCardW = 202.0f * g_scale * g_cardScale;
                            const int cols = std::max(1, static_cast<int>((usableW + gap) / (minCardW + gap)));
                            const float tileW = std::max(80.0f * g_scale, (usableW - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols));
                            const float tileH = tileW * 1.24f;
                            const int totalRows = (static_cast<int>(rows.size()) + cols - 1) / cols;
                            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, gap));
                            ImGuiListClipper clipper;
                            clipper.Begin(totalRows, tileH + gap);
                            while (clipper.Step())
                            {
                                for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r)
                                {
                                    for (int col = 0; col < cols; ++col)
                                    {
                                        const int idx = r * cols + col;
                                        if (idx >= static_cast<int>(rows.size())) break;
                                        const auto& er = rows[idx];
                                        const bool owned = Checklist::IsOwned(er.key);
                                        const bool spoilHide = (opt.noSpoilers && !owned);
                                        const bool sel = (s_ccSelKey == er.key);
                                        if (col > 0) ImGui::SameLine(0.0f, gap);
                                        ImGui::PushID(static_cast<int>(er.key));
                                        const ImVec2 p0 = ImGui::GetCursorScreenPos();
                                        const ImVec2 p1(p0.x + tileW, p0.y + tileH);
                                        const ImVec2 bc(p1.x - 15 * g_scale, p0.y + 15 * g_scale);
                                        const bool inBadge = ImGui::IsMouseHoveringRect(ImVec2(bc.x - 14 * g_scale, bc.y - 14 * g_scale), ImVec2(bc.x + 14 * g_scale, bc.y + 14 * g_scale));
                                        if (ImGui::InvisibleButton("##mptile", ImVec2(tileW, tileH)))
                                        {
                                            s_ccSelKey = er.key;
                                            s_ccSelSetKey.clear();
                                            s_ccDetailScroll = true;
                                            if (inBadge || ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) Checklist::CycleManual(er.key);
                                        }
                                        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) { s_ccSelKey = er.key; Checklist::CycleManual(er.key); }
                                        const bool hov = ImGui::IsItemHovered();
                                        if (hov && !spoilHide)
                                        {
                                            ImGui::BeginTooltip();
                                            ImGui::TextUnformatted(er.name.c_str());
                                            if (!er.sub.empty()) ImGui::TextDisabled("%s", er.sub.c_str());
                                            ImGui::EndTooltip();
                                        }
                                        const Checklist::MountEntry* mountData = inMountsMode ? Checklist::FindMount(er.key) : nullptr;
                                        const bool legendaryMount = mountData && Checklist::IsLegendaryMount(*mountData);
                                        const ImU32 mpTc = spoilHide
                                            ? IM_COL32(87, 77, 64, 175)
                                            : (legendaryMount ? TierColor(5) : TierColor(1));
                                        ml::ui::Widgets::DrawTexturedRarityCardBg(edl, p0, p1, mpTc, spoilHide ? ml::ui::Sigil::None : ml::ui::Sigil::MountsPets, g_scale, owned, false);
                                        if (hov && !sel)
                                            edl->AddRectFilled(p0, p1, IM_COL32(230, 209, 171, 10), 3.5f * g_scale);

                                        const float footerH = 36.0f * g_scale;
                                        const ImVec2 f0(p0.x + 2, p1.y - footerH), f1(p1.x - 2, p1.y - 2);
                                        edl->AddRectFilledMultiColor(f0, f1, IM_COL32(14, 13, 14, 195), IM_COL32(14, 13, 14, 195),
                                                                     IM_COL32(12, 11, 12, 244), IM_COL32(12, 11, 12, 244));
                                        edl->AddRectFilled(ImVec2(f0.x, f0.y), ImVec2(f1.x, f0.y + 2.0f * g_scale),
                                                           owned ? IM_COL32(84, 215, 128, 255) : mpTc);

                                        const float artSz = std::min(tileW - 28 * g_scale, tileH - footerH - 18 * g_scale);
                                        const float acx = (p0.x + p1.x) * 0.5f;
                                        const float acy = p0.y + (tileH - footerH) * 0.5f + 4 * g_scale;
                                        DrawKeyVisual(edl, ImVec2(acx - artSz * 0.5f, acy - artSz * 0.5f), ImVec2(acx + artSz * 0.5f, acy + artSz * 0.5f),
                                                      er.key, ChecklistCat::MountsPets, mpTc, nullptr, true, owned, 7.0f, 1.0f, spoilHide);

                                        ml::ui::Widgets::DrawTexturedRarityCardFrame(edl, p0, p1, mpTc, g_scale, false);
                                        if (sel)
                                            edl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(kGold), 3.5f * g_scale, 0, 2.0f * g_scale);
                                        else if (hov)
                                            edl->AddRect(p0, p1, mpTc, 3.5f * g_scale, 0, 1.5f * g_scale);
                                        DrawCheckBadge(edl, bc, 10.5f * g_scale, owned, false);

                                        const char* nm = spoilHide ? "???" : er.name.c_str();
                                        ImFont* labelFont = ImGui::GetFont();
                                        const float labelSize = ImGui::GetFontSize() * 0.92f;
                                        char fittedName[160];
                                        FitCardLabelBuf(labelFont, labelSize, nm, tileW - 16.0f * g_scale, fittedName, sizeof fittedName);
                                        const ImVec2 nsz = labelFont->CalcTextSizeA(labelSize, FLT_MAX, 0.0f, fittedName);
                                        const float txtX = f0.x + std::max(6.0f * g_scale, ((f1.x - f0.x) - nsz.x) * 0.5f);
                                        const float txtY = f0.y + 2.0f * g_scale + ((f1.y - f0.y - 2.0f * g_scale) - nsz.y) * 0.5f;
                                        edl->PushClipRect(ImVec2(f0.x + 3 * g_scale, f0.y + 2 * g_scale), ImVec2(f1.x - 3 * g_scale, f1.y - 2 * g_scale), true);
                                        edl->AddText(labelFont, labelSize, ImVec2(txtX, txtY),
                                                     ImGui::ColorConvertFloat4ToU32(owned ? kGood : kText), fittedName);
                                        edl->PopClipRect();
                                        ImGui::PopID();
                                    }
                                }
                            }
                            ImGui::PopStyleVar();
                        }
                        else
                        {
                            const float mpCardH = 48.0f * g_scale;
                            const float mpGap   = 4.0f * g_scale;
                            const float rowH    = mpCardH + mpGap;
                            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, mpGap));
                            ImGuiListClipper clipper;
                            clipper.Begin(static_cast<int>(rows.size()), rowH);
                            while (clipper.Step())
                            {
                                for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r)
                                {
                                    const auto& er = rows[r];
                                    const bool owned = Checklist::IsOwned(er.key);
                                    const bool spoilHide = (opt.noSpoilers && !owned);
                                    const bool sel = (s_ccSelKey == er.key);
                                    const bool isTrk = (Checklist::TrackedKey() == er.key);
                                    const Checklist::MountEntry* mountData = inMountsMode ? Checklist::FindMount(er.key) : nullptr;
                                    const Checklist::PetEntry*   petData   = !inMountsMode ? Checklist::FindPet(er.key) : nullptr;
                                    const bool legendaryMount = mountData && Checklist::IsLegendaryMount(*mountData);
                                    const bool canGuideMp = !spoilHide && (er.hasCoord || isTrk);

                                    ImGui::PushID(static_cast<int>(er.key));
                                    const ImVec2 p0 = ImGui::GetCursorScreenPos();
                                    const float rowFullW = ImGui::GetContentRegionAvail().x;
                                    const ImVec2 p1(p0.x + rowFullW, p0.y + mpCardH);
                                    const float midY = (p0.y + p1.y) * 0.5f;
                                    const ImVec2 bc(p1.x - 18.0f * g_scale, midY);
                                    const bool inBadge = ImGui::IsMouseHoveringRect(ImVec2(bc.x - 14.0f * g_scale, bc.y - 14.0f * g_scale),
                                                                                    ImVec2(bc.x + 14.0f * g_scale, bc.y + 14.0f * g_scale));

                                    const char* actLbl = TR("Guide");
                                    const ImVec2 actTs = ImGui::CalcTextSize(actLbl);
                                    const float actPillW = canGuideMp ? (actTs.x + 22.0f * g_scale) : 0.0f;
                                    const float actPillH = 24.0f * g_scale;
                                    const float checkReserveW = 34.0f * g_scale;
                                    const float actZoneW = canGuideMp ? (actPillW + 6.0f * g_scale) : 0.0f;
                                    const float mainClickW = std::max(60.0f, rowFullW - checkReserveW - actZoneW);

                                    if (ImGui::InvisibleButton("##mprow", ImVec2(mainClickW, mpCardH)))
                                    {
                                        s_ccSelKey = er.key; s_ccSelSetKey.clear(); s_ccDetailScroll = true;
                                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) Checklist::CycleManual(er.key);
                                    }
                                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) { s_ccSelKey = er.key; Checklist::CycleManual(er.key); }
                                    const bool rowHov = ImGui::IsItemHovered();

                                    bool actHov = false;
                                    ImGui::SameLine(0.0f, 0.0f);
                                    if (ImGui::InvisibleButton("##mpact", ImVec2(actZoneW + checkReserveW, mpCardH)))
                                    {
                                        if (inBadge) Checklist::CycleManual(er.key);
                                        else if (canGuideMp)
                                        {
                                            if (isTrk) CancelTrackedItem(er.key);
                                            else
                                            {
                                                const float ey = mountData ? mountData->y : (petData ? petData->y : 0.0f);
                                                const uint32_t pid = MapPins::AddPin(er.x, ey, er.z, PinKind::Collectible, er.key, er.name.c_str(), er.sub.c_str(), 4.0f);
                                                if (pid) { MapPins::FollowPin(pid); Checklist::SetTrackedKey(er.key); }
                                                events::SetWorldMapPin(er.x, ey, er.z, 0);
                                                s_ccSelKey = er.key; s_ccSelSetKey.clear();
                                            }
                                        }
                                    }
                                    actHov = canGuideMp && ImGui::IsItemHovered() && !inBadge;
                                    const bool hov = rowHov || actHov || inBadge;

                                    if (rowHov && !spoilHide)
                                    {
                                        ImGui::BeginTooltip();
                                        ImGui::TextColored(legendaryMount ? ImGui::ColorConvertU32ToFloat4(TierColor(5)) : kText, "%s", er.name.c_str());
                                        if (!er.sub.empty()) ImGui::TextDisabled("%s", er.sub.c_str());
                                        ImGui::EndTooltip();
                                    }
                                    const ImU32 mpTc = spoilHide
                                        ? IM_COL32(87, 77, 64, 175)
                                        : (legendaryMount ? TierColor(5) : TierColor(1));
                                    const ImU32 rowBg = (r & 1) ? IM_COL32(23, 26, 33, 245) : IM_COL32(19, 22, 29, 245); // #171A21 / #13161D
                                    edl->AddRectFilled(p0, p1, rowBg, 2.0f * g_scale);
                                    if (hov && !sel)
                                        edl->AddRectFilled(p0, p1, IM_COL32(230, 209, 171, 10), 2.0f * g_scale);
                                    edl->AddRect(ImVec2(std::floor(p0.x) + 0.5f, std::floor(p0.y) + 0.5f),
                                                 ImVec2(std::floor(p1.x) - 0.5f, std::floor(p1.y) - 0.5f),
                                                 sel ? ImGui::ColorConvertFloat4ToU32(kGold)
                                                     : (hov ? mpTc : IM_COL32(74, 56, 27, 225)), // #4A381B
                                                 2.0f * g_scale, 0, sel ? 1.8f * g_scale : 1.0f * g_scale);

                                    const float th = 40.0f * g_scale;
                                    const ImVec2 tp0(p0.x + 8.0f * g_scale, p0.y + (mpCardH - th) * 0.5f);
                                    const ImVec2 tp1(tp0.x + th, tp0.y + th);
                                    DrawKeyVisual(edl, tp0, tp1, er.key, ChecklistCat::MountsPets,
                                                  legendaryMount ? TierColor(5) : ImGui::ColorConvertFloat4ToU32(kGoldDim),
                                                  nullptr, true, owned, 5.0f, 1.0f, spoilHide);

                                    DrawCheckBadge(edl, bc, 9.5f * g_scale, owned, isTrk);
                                    float rightBlockLeft = p1.x - checkReserveW;
                                    if (canGuideMp)
                                    {
                                        const ImVec2 ap0(rightBlockLeft - actPillW, midY - actPillH * 0.5f);
                                        const ImVec2 ap1(rightBlockLeft, midY + actPillH * 0.5f);
                                        const ImU32 aBg = isTrk
                                            ? (actHov ? IM_COL32(46, 104, 66, 248) : IM_COL32(34, 78, 50, 242))
                                            : (actHov ? IM_COL32(147, 19, 19, 250) : IM_COL32(110, 16, 20, 238));
                                        edl->AddRectFilled(ap0, ap1, aBg, actPillH * 0.5f);
                                        edl->AddRect(ap0, ap1, isTrk ? IM_COL32(84, 212, 134, 215) : IM_COL32(230, 209, 171, actHov ? 200 : 120), actPillH * 0.5f);
                                        DrawMiniTarget(edl, ImVec2(ap0.x + 10.0f * g_scale, midY), 4.8f * g_scale, IM_COL32(246, 244, 238, 245));
                                        edl->AddText(ImVec2(ap0.x + 17.0f * g_scale, midY - actTs.y * 0.5f), IM_COL32(248, 244, 236, 252), actLbl);
                                        rightBlockLeft = ap0.x - 8.0f * g_scale;
                                    }
                                    if (!spoilHide && er.hasCoord && ls.hasPos)
                                    {
                                        char dStr[24];
                                        FormatDist(hypotf(er.x - ls.playerX, er.z - ls.playerZ), dStr, sizeof dStr);
                                        const ImVec2 dsz = ImGui::CalcTextSize(dStr);
                                        edl->AddText(ImVec2(rightBlockLeft - dsz.x, midY - dsz.y * 0.5f),
                                                     ImGui::ColorConvertFloat4ToU32(kTextDim), dStr);
                                        rightBlockLeft -= (dsz.x + 8.0f * g_scale);
                                    }

                                    const float textX = tp1.x + 10.0f * g_scale;
                                    const float lineY = midY - ImGui::GetTextLineHeight() * 0.5f;
                                    const char* dispNm = spoilHide ? "???" : er.name.c_str();
                                    const ImVec2 nmSz = ImGui::CalcTextSize(dispNm);
                                    edl->PushClipRect(ImVec2(textX, p0.y), ImVec2(std::max(textX + 24.0f, rightBlockLeft - 4.0f * g_scale), p1.y), true);
                                    edl->AddText(ImVec2(textX, lineY),
                                                 (!spoilHide && legendaryMount) ? TierColor(5) : ImGui::ColorConvertFloat4ToU32(spoilHide ? kMuted : kText),
                                                 dispNm);
                                    if (!spoilHide && !er.sub.empty())
                                    {
                                        char subLine[192];
                                        if (legendaryMount)
                                            snprintf(subLine, sizeof subLine, " \xC2\xB7 %s \xC2\xB7 %s", er.sub.c_str(), TR(TierNameKey(5)));
                                        else
                                            snprintf(subLine, sizeof subLine, " \xC2\xB7 %s", er.sub.c_str());
                                        edl->AddText(ImVec2(textX + nmSz.x, lineY), ImGui::ColorConvertFloat4ToU32(kTextDim), subLine);
                                    }
                                    edl->PopClipRect();
                                    ImGui::PopID();
                                }
                            }
                            ImGui::PopStyleVar();
                        }
                        };
                        if (inMountsMode)
                        {
                            ImGui::TextColored(kGold, "%s", TR("Normal mounts"));
                            drawEntityRows(normalMountRows);
                            ImGui::Spacing();
                            ImGui::Separator();
                            ImGui::TextColored(kGold, "%s", TR("Legendary mounts"));
                            drawEntityRows(legendaryMountRows);
                        }
                        else drawEntityRows(erows);
                    }
                    ImGui::EndChild();
                }
                else
                {
                // Build filtered item list (cached across frames; nearby key-set changes debounced to prevent UI jitter)
                static std::vector<const Item*> s_cachedRows;
                static std::unordered_map<uint32_t, std::pair<long long, int>> s_cachedCraftEcon;
                static CcNavMode   s_cNav           = static_cast<CcNavMode>(-1);
                static int         s_cCat           = -1;
                static int         s_cSub           = -99;
                static int         s_cMiss          = -1;
                static int         s_cNear          = -1;
                static int         s_cSort          = -1;
                static int         s_cCraftSt       = -1;
                static bool        s_cCraftRdy      = false;
                static bool        s_cCraftProf     = false;
                static int         s_cOrigin        = -1;
                static int         s_cTier          = 99;
                static bool        s_cNoSpoil       = false;
                static bool        s_cHideNoSrc     = false;
                static std::string s_cQuery;
                static uint64_t    s_cVer           = 0;
                static uint64_t    s_cNearSetStamp  = 0;
                static ULONGLONG   s_lastNearMs     = 0;

                const ULONGLONG nowMs = GetTickCount64();
                const bool baseDirty = (forceNearRefresh ||
                                        s_cNav != s_ccNav || s_cCat != s_ccCat || s_cSub != s_ccSub ||
                                        s_cMiss != s_onlyMissing || s_cNear != s_onlyNearby ||
                                        s_cSort != s_sortMode || s_cCraftSt != s_craftStation ||
                                        s_cCraftRdy != s_craftReadyOnly || s_cCraftProf != s_craftProfitOnly ||
                                        s_cOrigin != s_originFilter || s_cTier != s_tierFilter ||
                                        s_cNoSpoil != opt.noSpoilers || s_cHideNoSrc != opt.hideNoSourceItems ||
                                        s_cQuery != q || s_cVer != curVer);
                // When filtering only-nearby items, wait at least 3.0s between key-set updates so tiles stay steady under the cursor;
                // when simply sorting a full category by closest, NEVER auto-jump rows on movement — user clicks "Refresh" or changes filter.
                const bool nearSetDirty = (s_onlyNearby != 0 && s_cNearSetStamp != nearSetStamp && (nowMs - s_lastNearMs >= 3000));
                const bool dirtyList = baseDirty || nearSetDirty;

                auto matchesOrigin = [&](uint32_t key) -> bool {
                    return Checklist::PassesSourceFilter(Checklist::SourcesOf(key), s_originFilter, opt.hideNoSourceItems);
                };
                auto matchesTier = [&](int t) -> bool {
                    if (s_tierFilter == 0) return true;
                    if (s_tierFilter == -1) return t >= 3;
                    if (s_tierFilter == 5) return t >= 5;
                    return t == s_tierFilter;
                };

                if (dirtyList)
                {
                    s_cNav          = s_ccNav;
                    s_cCat          = s_ccCat;
                    s_cSub          = s_ccSub;
                    s_cMiss         = s_onlyMissing;
                    s_cNear         = s_onlyNearby;
                    s_cSort         = s_sortMode;
                    s_cCraftSt      = s_craftStation;
                    s_cCraftRdy     = s_craftReadyOnly;
                    s_cCraftProf    = s_craftProfitOnly;
                    s_cOrigin       = s_originFilter;
                    s_cTier         = s_tierFilter;
                    s_cNoSpoil      = opt.noSpoilers;
                    s_cHideNoSrc    = opt.hideNoSourceItems;
                    s_cQuery        = q;
                    s_cVer          = curVer;
                    s_cNearSetStamp = nearSetStamp;
                    s_lastNearMs    = nowMs;

                    s_cachedRows.clear();
                    s_cachedCraftEcon.clear();
                    Recipes::BuildIndex();
                    if (inCraftMode)
                    {
                        const auto& entries = Recipes::Entries();
                        s_cachedRows.reserve(entries.size());
                        for (const Recipes::Entry& ge : entries)
                        {
                            if (!ge.isGear) continue;
                            const Item* it = ItemDb::Find(ge.key);
                            if (!it) continue;
                            if (!matchesTier(it->tier)) continue;
                            if (s_craftStation == 1 && !(ge.stationMask & Recipes::kStationForge)) continue;
                            if (s_craftStation == 2 && !(ge.stationMask & Recipes::kStationKuku)) continue;
                            if (s_craftStation == 3 && !(ge.stationMask & Recipes::kStationAlchemy)) continue;
                            if (s_craftStation == 4 && !(ge.stationMask & Recipes::kStationCarpentry)) continue;
                            Recipes::Evaluation ev{};
                            const long long pv = it->value > 0 ? it->value : 0;
                            const bool hasEcon = Recipes::EvaluateParsedLive(ge.parsed, pv, &ev);
                            if (s_craftReadyOnly && (!hasEcon || ev.craftable <= 0)) continue;
                            if (s_craftProfitOnly && (!hasEcon || ev.profitPerUnit <= 0)) continue;
                            if (!matchesOrigin(it->key)) continue;
                            if (s_onlyNearby && !findNearByKey(it->key)) continue;
                            if (!q.empty() &&
                                !Contains(it->name, q) &&
                                !Contains(it->stringKey, q) &&
                                !Contains(it->klass, q) &&
                                !Contains(it->tags, q) &&
                                !Contains(Checklist::PtBrName(it->key), q) &&
                                !Contains(Checklist::SourcesOf(it->key), q) &&
                                !Contains(TR(Checklist::CategoryName(Checklist::CategoryOf(*it))), q) &&
                                ge.loRecipes.find(q) == std::string::npos)
                            {
                                continue;
                            }
                            if (s_onlyMissing || opt.noSpoilers)
                            {
                                const bool isOwned = Checklist::IsOwned(it->key);
                                if (s_onlyMissing && isOwned) continue;
                                if (!q.empty() && opt.noSpoilers && !isOwned) continue;
                            }
                            if (hasEcon) s_cachedCraftEcon[it->key] = { ev.profitPerUnit, ev.craftable };
                            s_cachedRows.push_back(it);
                        }
                    }
                    else if (s_ccNav == CcNavMode::History)
                    {
                        const auto hist = Checklist::RecentHistory(300);
                        for (const auto& h : hist)
                        {
                            const Item* it = ItemDb::Find(h.first);
                            if (!it) continue;
                            if (!matchesTier(it->tier)) continue;
                            if (s_onlyNearby && !findNearByKey(it->key)) continue;
                            if (!q.empty() && !Contains(it->name, q) && !Contains(it->stringKey, q) &&
                                !Contains(it->klass, q) && !Contains(Checklist::PtBrName(it->key), q) &&
                                !Contains(Checklist::SourcesOf(it->key), q))
                            {
                                continue;
                            }
                            s_cachedRows.push_back(it);
                        }
                    }
                    else
                    {
                        const auto& catList = Checklist::Catalog();
                        s_cachedRows.reserve(catList.size());
                        for (const CachedItemMeta& m : catList)
                        {
                            const Item* it = m.item;
                            if (it->name.empty() && it->klass == "dev") continue;
                            if (s_ccNav == CcNavMode::Category)
                            {
                                if (m.cat != curCat) continue;
                                if (s_ccSub >= 0 && m.sub != s_ccSub) continue;
                            }
                            if (!matchesTier(it->tier)) continue;
                            if (!matchesOrigin(it->key)) continue;
                            if (s_onlyNearby && !findNearByKey(it->key)) continue;
                            if (canCraftBrowse && (s_craftReadyOnly || s_craftProfitOnly))
                            {
                                const Recipes::Entry* re = Recipes::Find(it->key);
                                if (!re) continue;
                                Recipes::Evaluation ev{};
                                const long long pv = it->value > 0 ? it->value : 0;
                                const bool hasEcon = Recipes::EvaluateParsedLive(re->parsed, pv, &ev);
                                if (s_craftReadyOnly && (!hasEcon || ev.craftable <= 0)) continue;
                                if (s_craftProfitOnly && (!hasEcon || ev.profitPerUnit <= 0)) continue;
                            }
                            if (!q.empty() &&
                                m.loName.find(q) == std::string::npos &&
                                m.loPtBrName.find(q) == std::string::npos &&
                                m.loKey.find(q) == std::string::npos &&
                                m.loClass.find(q) == std::string::npos &&
                                m.loTags.find(q) == std::string::npos &&
                                !Contains(Checklist::SourcesOf(it->key), q) &&
                                !Contains(TR(Checklist::CategoryName(m.cat)), q) &&
                                !Contains(TR(Checklist::SubCategoryName(m.cat, m.sub)), q))
                            {
                                continue;
                            }
                            const bool checkOwned = (s_ccNav == CcNavMode::MyCollection || s_onlyMissing || (!q.empty() && opt.noSpoilers));
                            if (checkOwned)
                            {
                                const bool isOwned = Checklist::IsOwned(it->key);
                                if (s_ccNav == CcNavMode::MyCollection && !isOwned) continue;
                                if (s_onlyMissing && isOwned) continue;
                                if (!q.empty() && opt.noSpoilers && !isOwned) continue;
                            }
                            s_cachedRows.push_back(it);
                        }
                    }

                    if (s_ccNav != CcNavMode::History)
                    {
                        if (s_sortMode == 3)
                        {
                            for (const Item* it : s_cachedRows)
                            {
                                if (s_cachedCraftEcon.find(it->key) != s_cachedCraftEcon.end()) continue;
                                if (const Recipes::Entry* re = Recipes::Find(it->key))
                                {
                                    Recipes::Evaluation ev{};
                                    const long long pv = it->value > 0 ? it->value : 0;
                                    if (Recipes::EvaluateParsedLive(re->parsed, pv, &ev))
                                        s_cachedCraftEcon[it->key] = { ev.profitPerUnit, ev.craftable };
                                }
                            }
                            std::sort(s_cachedRows.begin(), s_cachedRows.end(), [&](const Item* a, const Item* b) {
                                const auto ia = s_cachedCraftEcon.find(a->key);
                                const auto ib = s_cachedCraftEcon.find(b->key);
                                const bool ha = (ia != s_cachedCraftEcon.end());
                                const bool hb = (ib != s_cachedCraftEcon.end());
                                if (ha != hb) return ha;
                                if (ha && ia->second.first != ib->second.first)
                                    return ia->second.first > ib->second.first;
                                return _stricmp(ItemDisplayName(a), ItemDisplayName(b)) < 0;
                            });
                        }
                        else if (s_sortMode == 0)
                        {
                            std::sort(s_cachedRows.begin(), s_cachedRows.end(), [](const Item* a, const Item* b) {
                                return _stricmp(ItemDisplayName(a), ItemDisplayName(b)) < 0;
                            });
                        }
                        else if (s_sortMode == 1)
                        {
                            auto itemDist = [&](uint32_t key) -> float {
                                if (const auto* n = findNearByKey(key)) return n->dist;
                                if (ls.hasPos)
                                {
                                    Checklist::ItemCoord ic;
                                    if (Checklist::CoordsOf(key, &ic))
                                        return hypotf(ic.x - ls.playerX, ic.z - ls.playerZ);
                                }
                                return 1e9f;
                            };
                            std::sort(s_cachedRows.begin(), s_cachedRows.end(), [&](const Item* a, const Item* b) {
                                const float da = itemDist(a->key), db = itemDist(b->key);
                                if (da != db) return da < db;
                                return _stricmp(ItemDisplayName(a), ItemDisplayName(b)) < 0;
                            });
                        }
                        else if (s_sortMode == 2)
                        {
                            std::sort(s_cachedRows.begin(), s_cachedRows.end(), [](const Item* a, const Item* b) {
                                if (a->tier != b->tier) return a->tier > b->tier;
                                return _stricmp(ItemDisplayName(a), ItemDisplayName(b)) < 0;
                            });
                        }
                    }
                }
                const std::vector<const Item*>& rows = s_cachedRows;
                struct DupNameHash
                {
                    using is_transparent = void;
                    size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
                    size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
                    size_t operator()(const char* s) const noexcept { return std::hash<std::string_view>{}(s ? std::string_view(s) : std::string_view{}); }
                };
                static std::unordered_map<std::string, int, DupNameHash, std::equal_to<>> s_duplicateNames;
                static size_t s_duplicateCatalogSize = 0;
                static char   s_duplicateLanguage[32] = "";
                const auto& duplicateCatalog = Checklist::Catalog();
                if (s_duplicateCatalogSize != duplicateCatalog.size() || std::strcmp(s_duplicateLanguage, curLangCStr) != 0)
                {
                    s_duplicateNames.clear();
                    for (const CachedItemMeta& meta : duplicateCatalog)
                        if (meta.item) ++s_duplicateNames[ItemDisplayName(meta.item)];
                    s_duplicateCatalogSize = duplicateCatalog.size();
                    snprintf(s_duplicateLanguage, sizeof s_duplicateLanguage, "%s", curLangCStr);
                }

                if (s_ccNav == CcNavMode::History)
                {
                    DrawFarmPanel();

                    // Rule Audit: Recently Skipped items with 1-click Always / Never override (#4)
                    static loot::SkippedAuditRow s_auditBuf[24];
                    const int auditN = loot::CopySkippedAudit(s_auditBuf, 24);
                    ml::ui::Widgets::SectionCardBegin("hist_audit_card", TR("Rule Audit: Recently Skipped"), nullptr, g_fontSub, g_scale);
                    if (auditN == 0)
                    {
                        ml::ui::Widgets::DrawEmptyState(TR("Rule Audit: Recently Skipped"), TR("No items skipped by filters yet this session."), g_fontSub, g_scale, 76.0f);
                    }
                    else
                    {
                        const float auditH = std::min(176.0f, static_cast<float>(auditN) * 30.0f + 8.0f) * g_scale;
                        if (ImGui::BeginChild("##hist_audit_scroll", ImVec2(0, auditH), ImGuiChildFlags_None))
                        {
                            if (ImGui::BeginTable("##hist_audit_tbl", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg))
                            {
                                ImGui::TableSetupColumn("item", ImGuiTableColumnFlags_WidthStretch);
                                ImGui::TableSetupColumn("alw",  ImGuiTableColumnFlags_WidthFixed, 76.0f * g_scale);
                                ImGui::TableSetupColumn("nev",  ImGuiTableColumnFlags_WidthFixed, 76.0f * g_scale);
                                for (int ai = 0; ai < auditN; ++ai)
                                {
                                    const loot::SkippedAuditRow& ar = s_auditBuf[ai];
                                    const Item* it = ItemDb::Find(ar.itemKey);
                                    const char* disp = it ? ItemDisplayName(it) : ar.name;
                                    const auto ruleIt = c.itemRule.find(ar.itemKey);
                                    const int curRule = (ruleIt == c.itemRule.end()) ? 0 : ruleIt->second;

                                    ImGui::PushID(static_cast<int>(ar.itemKey) + 99100 + ai);
                                    ImGui::TableNextRow();
                                    ImGui::TableSetColumnIndex(0);
                                    ImGui::PushStyleColor(ImGuiCol_Text, (it && it->tier >= 2) ? ImGui::ColorConvertU32ToFloat4(TierColor(it->tier)) : kText);
                                    char lblBuf[112];
                                    snprintf(lblBuf, sizeof lblBuf, "%s  (%s)##aud_sel", disp, TranslateNearbyVerdict(ar.reason));
                                    if (ImGui::Selectable(lblBuf, s_ccSelKey == ar.itemKey))
                                    {
                                        s_ccSelKey = ar.itemKey;
                                        s_ccSelSetKey.clear();
                                        s_ccDetailScroll = true;
                                    }
                                    ImGui::PopStyleColor();

                                    ImGui::TableSetColumnIndex(1);
                                    const ImVec4 alwCol(0.14f, 0.36f, 0.22f, 0.96f);
                                    if (PrettyButton(TR("Always"), curRule == 1, curRule == 1 ? &alwCol : nullptr, 8.0f, 2.5f, 3.0f))
                                    {
                                        c.itemRule[ar.itemKey] = (curRule == 1) ? 0 : 1;
                                        if (c.itemRule[ar.itemKey] == 0) c.itemRule.erase(ar.itemKey);
                                        Settings::MarkDirty();
                                    }
                                    ImGui::TableSetColumnIndex(2);
                                    const ImVec4 nevCol(0.42f, 0.14f, 0.14f, 0.96f);
                                    if (PrettyButton(TR("Never"), curRule == -1, curRule == -1 ? &nevCol : nullptr, 8.0f, 2.5f, 3.0f))
                                    {
                                        c.itemRule[ar.itemKey] = (curRule == -1) ? 0 : -1;
                                        if (c.itemRule[ar.itemKey] == 0) c.itemRule.erase(ar.itemKey);
                                        Settings::MarkDirty();
                                    }
                                    ImGui::PopID();
                                }
                                ImGui::EndTable();
                            }
                        }
                        ImGui::EndChild();
                    }
                    ml::ui::Widgets::SectionCardEnd(g_scale);
                }

                ImGui::Dummy(ImVec2(0.0f, 8.0f * g_scale));

                if (ImGui::BeginChild("##cc_items_scroll", ImVec2(0, 0), ImGuiChildFlags_None))
                {
                    if (s_ccRestoreCenterScroll && s_ccSetBack.nav == CcNavMode::Category)
                    {
                        ImGui::SetScrollY(s_ccRestoreScrollY);
                        s_ccRestoreCenterScroll = false;
                    }
                    s_ccItemsScrollY = ImGui::GetScrollY();
                    ImDrawList* idl = ImGui::GetWindowDrawList();
                    if (opt.listStyle == 0)
                    {
                        const float gap = 15.0f * g_scale;
                        const float baseX = ImGui::GetCursorPosX();
                        const float availW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
                        const float outerPad = 14.0f * g_scale;
                        const float usableW = std::max(1.0f, availW - 2.0f * outerPad);
                        const float minCardW = 202.0f * g_scale * g_cardScale;
                        const int cols = std::max(1, static_cast<int>((usableW + gap) / (minCardW + gap)));
                        const float tileW = std::max(80.0f * g_scale, (usableW - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols));
                        const float tileH = tileW * 1.24f;
                        const float totalGridW = static_cast<float>(cols) * tileW + static_cast<float>(cols - 1) * gap;
                        const float startX = baseX + std::max(outerPad, (availW - totalGridW) * 0.5f);
                        const int totalRows = (static_cast<int>(rows.size()) + cols - 1) / cols;
                        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, gap));
                        static Checklist::GridSnapshot s_gridSnap;
                        Checklist::FillGridSnapshot(s_gridSnap);
                        ImGuiListClipper clipper;
                        clipper.Begin(totalRows, tileH + gap);
                        while (clipper.Step())
                        {
                            for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r)
                            {
                                for (int col = 0; col < cols; ++col)
                                {
                                    const int idx = r * cols + col;
                                    if (idx >= static_cast<int>(rows.size())) break;
                                    const Item* it = rows[idx];
                                    const auto stIt = s_gridSnap.states.find(it->key);
                                    const CheckEntryState es = (stIt != s_gridSnap.states.end()) ? stIt->second : CheckEntryState{};
                                    const bool owned = es.IsOwned();
                                    const bool spoilHide = (opt.noSpoilers && !owned);
                                    const bool sel = (s_ccSelKey == it->key);
                                    const bool isTrk = (s_gridSnap.trackedKey == it->key);
                                    const loot::Nearby* nearHit = findNearByKey(it->key);
                                    const char* dispName = spoilHide ? "???" : ItemDisplayName(it);
                                    char cardNameBuf[192];
                                    const char* cardName = dispName;
                                    if (!spoilHide)
                                    {
                                        const auto dupIt = s_duplicateNames.find(std::string_view(dispName));
                                        if (dupIt != s_duplicateNames.end() && dupIt->second > 1)
                                        {
                                            const size_t sep = it->stringKey.find_last_of('_');
                                            if (sep != std::string::npos && sep + 1 < it->stringKey.size())
                                            {
                                                const char* suffix = it->stringKey.c_str() + sep + 1;
                                                const size_t sufLen = it->stringKey.size() - (sep + 1);
                                                bool allDigits = (sufLen >= 3);
                                                for (size_t di = 0; di < sufLen && allDigits; ++di)
                                                    allDigits = (std::isdigit(static_cast<unsigned char>(suffix[di])) != 0);
                                                if (allDigits)
                                                {
                                                    snprintf(cardNameBuf, sizeof cardNameBuf, "%s #%s", dispName, suffix);
                                                    cardName = cardNameBuf;
                                                }
                                            }
                                        }
                                    }

                                    if (col == 0) ImGui::SetCursorPosX(startX);
                                    else          ImGui::SameLine(0.0f, gap);
                                    ImGui::PushID(static_cast<int>(it->key));
                                    const ImVec2 p0 = ImGui::GetCursorScreenPos();
                                    const ImVec2 p1(p0.x + tileW, p0.y + tileH);
                                    const ImVec2 bc(p1.x - 15 * g_scale, p0.y + 15 * g_scale);
                                    const float bHitR = 14.0f * g_scale;
                                    const bool inBadge = ImGui::IsMouseHoveringRect(ImVec2(bc.x - bHitR, bc.y - bHitR),
                                                                                    ImVec2(bc.x + bHitR, bc.y + bHitR));
                                    if (ImGui::InvisibleButton("##tile", ImVec2(tileW, tileH)))
                                    {
                                        if (ImGui::GetIO().KeyShift && s_ccSelKey != it->key)
                                        {
                                            s_compareKey = it->key;
                                        }
                                        else
                                        {
                                            s_ccSelKey = it->key;
                                            s_ccSelSetKey.clear();
                                            s_ccDetailScroll = true;
                                            if (inBadge || ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                                                Checklist::CycleManual(it->key);
                                        }
                                    }
                                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
                                    {
                                        s_ccSelKey = it->key;
                                        s_ccSelSetKey.clear();
                                    }
                                    DrawCardContextPopup("##card_ctx", it, spoilHide, owned, isTrk, nearHit);
                                    const bool hov = ImGui::IsItemHovered();
                                    const ImU32 tc = spoilHide ? IM_COL32(87, 77, 64, 175) : TierColor(it->tier);
                                    const int sigilType = spoilHide ? -1 : ItemSigilType(*it);
                                    // Layer 1: Obsidian stone background + category sigil (filigree frame drawn after footer backdrop)
                                    ml::ui::Widgets::DrawTexturedRarityCardBg(idl, p0, p1, tc, sigilType, g_scale, owned, false);
                                    if (hov && !sel)
                                        idl->AddRectFilled(p0, p1, IM_COL32(230, 209, 171, 10), 3.5f * g_scale);

                                    const float footerH = 56.0f * g_scale;
                                    const float topPad  = 26.0f * g_scale;

                                    // Layer 2: Subtle dark footer backdrop (rgba(10, 11, 15, 0.84)) drawn BEFORE the filigree frame
                                    const ImVec2 f0(p0.x + 1.5f * g_scale, p1.y - footerH), f1(p1.x - 1.5f * g_scale, p1.y - 1.5f * g_scale);
                                    const int fTopA = owned ? 168 : 186;
                                    const int fBotA = owned ? 204 : 214;
                                    const float fadeH = std::min(12.0f * g_scale, footerH * 0.28f);
                                    idl->AddRectFilledMultiColor(ImVec2(f0.x, f0.y - fadeH * 0.4f), ImVec2(f1.x, f0.y + fadeH),
                                                                 IM_COL32(10, 11, 15, 0), IM_COL32(10, 11, 15, 0),
                                                                 IM_COL32(10, 11, 15, fTopA), IM_COL32(10, 11, 15, fTopA));
                                    idl->AddRectFilledMultiColor(ImVec2(f0.x, f0.y + fadeH), f1,
                                                                 IM_COL32(10, 11, 15, fTopA), IM_COL32(10, 11, 15, fTopA),
                                                                 IM_COL32(10, 11, 15, fBotA), IM_COL32(10, 11, 15, fBotA));

                                    // Layer 3: Item artwork & 9-slice filigree frame on top of obsidian/sigil/footer backdrop
                                    const float artSz = std::min(tileW - 38 * g_scale, tileH - footerH - topPad - 12 * g_scale);
                                    const float acx = (p0.x + p1.x) * 0.5f;
                                    const float acy = p0.y + topPad + (tileH - footerH - topPad - 4.0f * g_scale) * 0.5f;
                                    DrawItemVisual(idl, ImVec2(acx - artSz * 0.5f, acy - artSz * 0.5f),
                                                   ImVec2(acx + artSz * 0.5f, acy + artSz * 0.5f),
                                                   Checklist::CategoryOf(*it), owned ? tc : IM_COL32(160, 148, 132, 205),
                                                   it, true, owned, 7.0f, 1.0f, spoilHide, true);

                                    ml::ui::Widgets::DrawTexturedRarityCardFrame(idl, p0, p1, tc, g_scale, owned);
                                    if (sel)
                                        idl->AddRect(p0, p1, spoilHide ? IM_COL32(134, 118, 91, 210) : tc, 3.5f * g_scale, 0, 2.0f * g_scale);
                                    else if (hov)
                                        idl->AddRect(p0, p1, tc, 3.5f * g_scale, 0, 1.5f * g_scale);

                                    // Layer 4a: Top-left/center badges (T1..T6, distance pill) rendered under the shattered glass when owned
                                    bool hasStaticGrid = false;
                                    const Checklist::ItemCoord* icGridPtr = nullptr;
                                    if (!nearHit && ls.hasPos && !spoilHide)
                                    {
                                        const auto cIt = s_gridSnap.coords.find(it->key);
                                        if (cIt != s_gridSnap.coords.end()) { hasStaticGrid = true; icGridPtr = &cIt->second; }
                                    }
                                    const bool hasDistPill = (nearHit != nullptr || hasStaticGrid);
                                    const float topRowCenterY = bc.y;
                                    float tierBadgeRight = p0.x + 7.0f * g_scale;
                                    if (!spoilHide)
                                    {
                                        char topBadge[24];
                                        snprintf(topBadge, sizeof topBadge, "T%d", it->tier);
                                        const ImVec2 tbs = ImGui::CalcTextSize(topBadge);
                                        const float tbH = tbs.y + 4.0f * g_scale;
                                        const ImVec2 tb0(p0.x + 7.0f * g_scale, topRowCenterY - tbH * 0.5f);
                                        const ImVec2 tb1(tb0.x + tbs.x + 10.0f * g_scale, tb0.y + tbH);
                                        idl->AddRectFilled(tb0, tb1, IM_COL32(12, 10, 9, 215), 5.0f);
                                        idl->AddRect(tb0, tb1, TierTintAlpha(it->tier, 175), 5.0f, 0, 1.0f);
                                        idl->AddText(ImVec2(tb0.x + 5.0f * g_scale, tb0.y + 2.0f * g_scale), tc, topBadge);
                                        tierBadgeRight = tb1.x;
                                    }

                                    const float checkCircleLeft = bc.x - 10.5f * g_scale;
                                    if (hasDistPill)
                                    {
                                        char distBuf[24];
                                        if (nearHit) FormatDist(nearHit->dist, distBuf, sizeof distBuf);
                                        else         FormatDist(hypotf(icGridPtr->x - ls.playerX, icGridPtr->z - ls.playerZ), distBuf, sizeof distBuf);
                                        const ImVec2 ds = ImGui::CalcTextSize(distBuf);
                                        const float icoSz = 9.0f * g_scale;
                                        const float distPillW = icoSz + ds.x + 13.0f * g_scale;
                                        const float distPillH = ds.y + 4.0f * g_scale;
                                        const float minDistX = tierBadgeRight + 6.0f * g_scale;
                                        const float maxDistX = checkCircleLeft - 6.0f * g_scale - distPillW;
                                        if (minDistX <= maxDistX)
                                        {
                                            const float rawDistX = p0.x + (tileW - distPillW) * 0.5f;
                                            const float distX = std::max(minDistX, std::min(rawDistX, maxDistX));
                                            const ImVec2 dp0(distX, topRowCenterY - distPillH * 0.5f);
                                            const ImVec2 dp1(dp0.x + distPillW, dp0.y + distPillH);
                                            idl->AddRectFilled(dp0, dp1, IM_COL32(14, 15, 17, 224), distPillH * 0.45f);
                                            idl->AddRect(dp0, dp1, nearHit ? IM_COL32(230, 209, 171, 175) : IM_COL32(134, 118, 91, 145), distPillH * 0.45f, 0, 1.0f);
                                            DrawMiniPin(idl, ImVec2(dp0.x + 8.0f * g_scale, (dp0.y + dp1.y) * 0.5f), icoSz * 0.52f,
                                                        ImGui::ColorConvertFloat4ToU32(nearHit ? kGold : kGoldDim));
                                            idl->AddText(ImVec2(dp0.x + icoSz + 8.0f * g_scale, dp0.y + 2.0f * g_scale),
                                                         ImGui::ColorConvertFloat4ToU32(nearHit ? kGold : kTextDim), distBuf);
                                        }
                                    }

                                    // Layer 4b: Frosted veil + tempered shattered-glass overlay when owned
                                    if (owned)
                                        ml::ui::Widgets::DrawTexturedRarityCardShatteredGlass(idl, p0, p1, g_scale);

                                    // Layer 4c: Checkmark badge & centered footer item name ON TOP of the shattered glass for crisp readability
                                    if (hov && inBadge)
                                        idl->AddCircle(bc, 13.0f * g_scale, ImGui::ColorConvertFloat4ToU32(kGold), 20, 1.6f);
                                    DrawCheckBadge(idl, bc, 10.5f * g_scale, owned, isTrk);

                                    const float textMaxW = std::max(24.0f * g_scale, tileW - 2.0f * (26.0f * g_scale));
                                    ImFont* gf = ImGui::GetFont();
                                    const float gfSz = ImGui::GetFontSize() * 0.90f;
                                    char line1[160], line2[160];
                                    SplitCardLabelTwoLinesBuf(gf, gfSz, cardName, textMaxW, line1, sizeof line1, line2, sizeof line2);
                                    const ImVec2 sz1 = line1[0] ? gf->CalcTextSizeA(gfSz, FLT_MAX, 0.0f, line1) : ImVec2(0, 0);
                                    const ImVec2 sz2 = line2[0] ? gf->CalcTextSizeA(gfSz, FLT_MAX, 0.0f, line2) : ImVec2(0, 0);
                                    const float lineStep = gfSz * 1.15f;
                                    const float totalTxtH = line2[0] ? (lineStep + sz2.y) : sz1.y;
                                    const float txtY1 = f0.y + ((f1.y - f0.y) - totalTxtH) * 0.5f - 1.0f * g_scale;
                                    const float cardCenterX = p0.x + tileW * 0.5f;
                                    const ImU32 nameCol = owned ? IM_COL32(203, 210, 220, 255) : IM_COL32(238, 228, 208, 248);
                                    idl->PushClipRect(ImVec2(p0.x + 22.0f * g_scale, f0.y - 2.0f * g_scale), ImVec2(p1.x - 22.0f * g_scale, f1.y - 3.0f * g_scale), true);
                                    if (line1[0])
                                        idl->AddText(gf, gfSz, ImVec2(cardCenterX - sz1.x * 0.5f, txtY1), nameCol, line1);
                                    if (line2[0])
                                        idl->AddText(gf, gfSz, ImVec2(cardCenterX - sz2.x * 0.5f, txtY1 + lineStep), nameCol, line2);
                                    idl->PopClipRect();

                                    if (hov && !spoilHide)
                                    {
                                        char tagBuf[64];
                                        ImGui::BeginTooltip();
                                        ImGui::TextColored(it->tier >= 2 ? ImGui::ColorConvertU32ToFloat4(TierColor(it->tier)) : kText, "%s", cardName);
                                        ImGui::TextDisabled("%s \xC2\xB7 %s (T%d)", FriendlyTagNameCStr(it->klass.c_str(), tagBuf, sizeof tagBuf), TR(TierNameKey(it->tier)), it->tier);
                                        Recipes::BuildIndex();
                                        if (const Recipes::Entry* re = Recipes::Find(it->key))
                                            DrawItemRecipeTooltipBody(it, re->recipes);
                                        ImGui::EndTooltip();
                                    }
                                    ImGui::PopID();
                                }
                            }
                        }
                        ImGui::PopStyleVar();
                    }
                    else
                    {
                        // 2-line CrimsonQoL rows: [40px icon] Line1: Name (with ellipsis) / Line2: Class · Tier  [PRONTO xN]  [dist + action + check]
                        const float cardH  = 56.0f * g_scale;
                        const float rowGap = 4.0f * g_scale;
                        const float rowH   = cardH + rowGap;
                        Recipes::BuildIndex();
                        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, rowGap));
                        ImGuiListClipper clipper;
                        clipper.Begin(static_cast<int>(rows.size()), rowH);
                        while (clipper.Step())
                        {
                            for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r)
                            {
                                const Item* it = rows[r];
                                if (!it) { ImGui::Dummy(ImVec2(0, cardH)); continue; }
                                const CheckEntryState es = Checklist::StateOf(it->key);
                                const bool owned = es.IsOwned();
                                const bool spoilHide = (opt.noSpoilers && !owned);
                                const bool sel = (s_ccSelKey == it->key);
                                const bool isTrk = (Checklist::TrackedKey() == it->key);
                                const loot::Nearby* nearHit = findNearByKey(it->key);
                                const ChecklistCat cat = Checklist::CategoryOf(*it);
                                const char* dispName = spoilHide ? "???" : ItemDisplayName(it);

                                Checklist::ItemCoord icRow{};
                                const bool hasStaticCoord = (!nearHit && !spoilHide && Checklist::CoordsOf(it->key, &icRow));
                                const bool hasNav = !spoilHide && (nearHit != nullptr || hasStaticCoord);

                                ImGui::PushID(static_cast<int>(it->key));
                                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                                const float rowFullW = ImGui::GetContentRegionAvail().x;
                                const ImVec2 p1(p0.x + rowFullW, p0.y + cardH);
                                const float midY = (p0.y + p1.y) * 0.5f;
                                const ImVec2 bc(p1.x - 18.0f * g_scale, midY);
                                const float bHitR = 14.0f * g_scale;
                                const bool inBadge = ImGui::IsMouseHoveringRect(ImVec2(bc.x - bHitR, bc.y - bHitR),
                                                                                ImVec2(bc.x + bHitR, bc.y + bHitR));

                                const char* actLbl = (hasNav || isTrk) ? TR("Guide") : TR("Goals");
                                const ImVec2 actTs = ImGui::CalcTextSize(actLbl);
                                const float actPillW = !spoilHide ? (actTs.x + 22.0f * g_scale) : 0.0f;
                                const float actPillH = 24.0f * g_scale;
                                const float checkReserveW = 34.0f * g_scale;
                                const float actZoneW = !spoilHide ? (actPillW + 6.0f * g_scale) : 0.0f;
                                const float mainClickW = std::max(60.0f, rowFullW - checkReserveW - actZoneW);

                                if (ImGui::InvisibleButton("##lrow", ImVec2(mainClickW, cardH)))
                                {
                                    if (ImGui::GetIO().KeyShift && s_ccSelKey != it->key)
                                    {
                                        s_compareKey = it->key;
                                    }
                                    else
                                    {
                                        s_ccSelKey = it->key;
                                        s_ccSelSetKey.clear();
                                        s_ccDetailScroll = true;
                                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                                            Checklist::CycleManual(it->key);
                                    }
                                }
                                if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
                                {
                                    s_ccSelKey = it->key;
                                    s_ccSelSetKey.clear();
                                }
                                DrawCardContextPopup("##lcard_ctx", it, spoilHide, owned, isTrk, nearHit);
                                const bool rowHov = ImGui::IsItemHovered();

                                bool actHov = false;
                                if (!spoilHide)
                                {
                                    ImGui::SameLine(0.0f, 0.0f);
                                    if (ImGui::InvisibleButton("##lact", ImVec2(actZoneW + checkReserveW, cardH)))
                                    {
                                        if (inBadge)
                                        {
                                            Checklist::CycleManual(it->key);
                                        }
                                        else if (isTrk)
                                        {
                                            CancelTrackedItem(it->key);
                                        }
                                        else if (hasNav)
                                        {
                                            PinAndNavigateItem(it->key);
                                            s_ccSelKey = it->key;
                                            s_ccSelSetKey.clear();
                                        }
                                        else
                                        {
                                            ToggleWishlist(it->key);
                                        }
                                    }
                                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
                                    {
                                        s_ccSelKey = it->key;
                                        s_ccSelSetKey.clear();
                                        ImGui::OpenPopup("##lcard_ctx");
                                    }
                                    actHov = ImGui::IsItemHovered() && !inBadge;
                                }
                                else
                                {
                                    ImGui::SameLine(0.0f, 0.0f);
                                    if (ImGui::InvisibleButton("##lchk", ImVec2(checkReserveW, cardH)))
                                        Checklist::CycleManual(it->key);
                                }

                                const bool hov = rowHov || actHov || inBadge;
                                const ImU32 tc = spoilHide ? IM_COL32(87, 77, 64, 175) : TierColor(it->tier);
                                const ImU32 rowBg = (r & 1) ? IM_COL32(23, 26, 33, 245) : IM_COL32(19, 22, 29, 245); // #171A21 / #13161D
                                idl->AddRectFilled(p0, p1, rowBg, 2.0f * g_scale);
                                if (hov && !sel)
                                    idl->AddRectFilled(p0, p1, IM_COL32(230, 209, 171, 10), 2.0f * g_scale);
                                if (!spoilHide)
                                    ml::ui::Widgets::DrawRarityAccentBar(idl, ImVec2(p0.x + 1.0f * g_scale, p0.y + 4.0f * g_scale),
                                                                         ImVec2(p0.x + 1.0f * g_scale, p1.y - 4.0f * g_scale),
                                                                         it->tier, g_scale);
                                idl->AddRect(ImVec2(std::floor(p0.x) + 0.5f, std::floor(p0.y) + 0.5f),
                                             ImVec2(std::floor(p1.x) - 0.5f, std::floor(p1.y) - 0.5f),
                                             sel ? (spoilHide ? IM_COL32(134, 118, 91, 210) : tc)
                                                 : (hov ? tc : IM_COL32(74, 56, 27, 225)), // #4A381B
                                             2.0f * g_scale, 0, sel ? 1.8f * g_scale : 1.0f * g_scale);

                                // Left 40px square icon with Tier border & subtle aura
                                const float th = 40.0f * g_scale;
                                const ImVec2 tp0(p0.x + 8.0f * g_scale, p0.y + (cardH - th) * 0.5f);
                                const ImVec2 tp1(tp0.x + th, tp0.y + th);
                                idl->AddRectFilledMultiColor(tp0, tp1, IM_COL32(14, 15, 17, 245), IM_COL32(14, 15, 17, 245),
                                                             spoilHide ? IM_COL32(21, 20, 25, 245) : TierTintAlpha(it->tier, 54),
                                                             spoilHide ? IM_COL32(21, 20, 25, 245) : TierTintAlpha(it->tier, 54));
                                idl->AddRect(tp0, tp1, spoilHide ? IM_COL32(58, 50, 42, 160) : TierColor(it->tier), 4.5f, 0, 1.4f);
                                DrawItemVisual(idl, ImVec2(tp0.x + 1.5f, tp0.y + 1.5f), ImVec2(tp1.x - 1.5f, tp1.y - 1.5f), cat,
                                               owned ? TierColor(it->tier) : IM_COL32(158, 146, 130, 210),
                                               it, true, owned, 4.0f, owned ? 0.78f : 1.0f, spoilHide);

                                // Right compact block: [Distance] + [Action Pill] + [Check Badge]
                                if (hov && inBadge)
                                    idl->AddCircle(bc, 12.5f * g_scale, ImGui::ColorConvertFloat4ToU32(kGold), 20, 1.5f);
                                DrawCheckBadge(idl, bc, 9.5f * g_scale, owned, isTrk);

                                float rightBlockLeft = p1.x - checkReserveW;
                                if (!spoilHide)
                                {
                                    const ImVec2 ap0(rightBlockLeft - actPillW, midY - actPillH * 0.5f);
                                    const ImVec2 ap1(rightBlockLeft, midY + actPillH * 0.5f);
                                    const bool wishOn = !(hasNav || isTrk) && IsWishlisted(it->key);
                                    const ImU32 aBg = (isTrk || wishOn)
                                        ? (actHov ? IM_COL32(46, 104, 66, 248) : IM_COL32(34, 78, 50, 242))
                                        : (hasNav ? (actHov ? IM_COL32(147, 19, 19, 250) : IM_COL32(110, 16, 20, 238))
                                                  : (actHov ? IM_COL32(58, 50, 36, 245) : IM_COL32(34, 34, 38, 235)));
                                    const ImU32 aBd = (isTrk || wishOn)
                                        ? IM_COL32(84, 212, 134, 215)
                                        : IM_COL32(230, 209, 171, actHov ? 200 : 120);
                                    idl->AddRectFilled(ap0, ap1, aBg, actPillH * 0.5f);
                                    idl->AddRect(ap0, ap1, aBd, actPillH * 0.5f);
                                    DrawMiniTarget(idl, ImVec2(ap0.x + 10.0f * g_scale, midY), 4.8f * g_scale,
                                                   (isTrk || wishOn) ? IM_COL32(180, 248, 202, 255) : IM_COL32(246, 244, 238, 245));
                                    idl->AddText(ImVec2(ap0.x + 17.0f * g_scale, midY - actTs.y * 0.5f),
                                                 IM_COL32(248, 244, 236, 252), actLbl);
                                    rightBlockLeft = ap0.x - 8.0f * g_scale;
                                }

                                char dStr[24] = "";
                                bool dNear = false;
                                if (nearHit)
                                {
                                    FormatDist(nearHit->dist, dStr, sizeof dStr);
                                    dNear = true;
                                }
                                else if (ls.hasPos && hasStaticCoord)
                                {
                                    FormatDist(hypotf(icRow.x - ls.playerX, icRow.z - ls.playerZ), dStr, sizeof dStr);
                                }
                                if (dStr[0])
                                {
                                    const ImVec2 ds = ImGui::CalcTextSize(dStr);
                                    const float dx = rightBlockLeft - ds.x;
                                    idl->AddText(ImVec2(dx, midY - ds.y * 0.5f),
                                                 ImGui::ColorConvertFloat4ToU32(dNear ? kGold : kTextDim), dStr);
                                    rightBlockLeft = dx - 10.0f * g_scale;
                                }

                                // Craft readiness check: ONLY show "PRONTO xN" badge on the row when craftable
                                const Recipes::Entry* craftEntry = !spoilHide ? Recipes::Find(it->key) : nullptr;
                                const bool hasCraftRec = (craftEntry != nullptr);
                                bool isRdy = false;
                                int recBatch = 0;
                                if (hasCraftRec)
                                {
                                    int bestHave = 0, bestTot = 0;
                                    isRdy = BestRecipeReadiness(craftEntry->parsed, &bestHave, &bestTot);
                                    if (isRdy)
                                    {
                                        auto eIt = s_cachedCraftEcon.find(it->key);
                                        if (eIt != s_cachedCraftEcon.end())
                                        {
                                            recBatch = eIt->second.second;
                                        }
                                        else
                                        {
                                            Recipes::Evaluation ev{};
                                            if (Recipes::EvaluateParsedLive(craftEntry->parsed, it->value > 0 ? it->value : 0, &ev))
                                                recBatch = ev.craftable;
                                        }
                                    }
                                }

                                const float tx = tp1.x + 10.0f * g_scale;
                                char subBuf[128], tagBuf[64];
                                if (spoilHide)
                                    snprintf(subBuf, sizeof subBuf, "%s", TR(Checklist::CategoryName(cat)));
                                else
                                    snprintf(subBuf, sizeof subBuf, "%s \xC2\xB7 %s",
                                             it->klass.empty() ? TR(Checklist::CategoryName(cat)) : FriendlyTagNameCStr(it->klass.c_str(), tagBuf, sizeof tagBuf),
                                             TR(TierNameKey(it->tier)));

                                float textClipRight = rightBlockLeft - 4.0f * g_scale;
                                if (isRdy)
                                {
                                    char rdyBuf[48];
                                    snprintf(rdyBuf, sizeof rdyBuf, "%s x%d", TR("READY"), std::max(1, recBatch));
                                    const ImVec2 rsz = ImGui::CalcTextSize(rdyBuf);
                                    const float rpw = rsz.x + 12.0f * g_scale;
                                    const float rph = rsz.y + 4.0f * g_scale;
                                    const float rx = rightBlockLeft - rpw - 4.0f * g_scale;
                                    if (rx > tx + 36.0f * g_scale)
                                    {
                                        const ImVec2 rp0(rx, midY - rph * 0.5f);
                                        const ImVec2 rp1(rx + rpw, midY + rph * 0.5f);
                                        idl->AddRectFilled(rp0, rp1, IM_COL32(34, 92, 54, 238), 4.0f * g_scale);
                                        idl->AddRect(rp0, rp1, IM_COL32(92, 212, 138, 205), 4.0f * g_scale);
                                        idl->AddText(ImVec2(rp0.x + 6.0f * g_scale, midY - rsz.y * 0.5f),
                                                     IM_COL32(156, 224, 180, 255), rdyBuf);
                                        textClipRight = rp0.x - 8.0f * g_scale;
                                    }
                                }

                                const float maxTextW = std::max(24.0f * g_scale, textClipRight - tx);
                                ImFont* nameFont = ImGui::GetFont();
                                const float nameSz = ImGui::GetFontSize();
                                ImFont* subFont = g_fontSmall ? g_fontSmall : nameFont;
                                const float subSz = subFont->FontSize;
                                const float lineGap = 3.0f * g_scale;
                                const float blockH = nameSz + lineGap + subSz;
                                const float line1Y = p0.y + (cardH - blockH) * 0.5f;
                                const float line2Y = line1Y + nameSz + lineGap;
                                char fittedName[160], fittedSub[160];
                                FitCardLabelBuf(nameFont, nameSz, dispName, maxTextW, fittedName, sizeof fittedName);
                                FitCardLabelBuf(subFont, subSz, subBuf, maxTextW, fittedSub, sizeof fittedSub);

                                idl->PushClipRect(ImVec2(tx, p0.y), ImVec2(std::max(tx + 24.0f, textClipRight), p1.y), true);
                                idl->AddText(nameFont, nameSz, ImVec2(tx, line1Y),
                                             (!spoilHide && it->tier >= 2) ? TierColor(it->tier) : ImGui::ColorConvertFloat4ToU32(spoilHide ? kMuted : kText),
                                             fittedName);
                                idl->AddText(subFont, subSz, ImVec2(tx, line2Y), ImGui::ColorConvertFloat4ToU32(kTextDim), fittedSub);
                                idl->PopClipRect();

                                // Tooltip (IsItemHovered): full ingredient list + detailed profit breakdown
                                if (rowHov && !spoilHide)
                                {
                                    ImGui::BeginTooltip();
                                    ImGui::TextColored(it->tier >= 2 ? ImGui::ColorConvertU32ToFloat4(TierColor(it->tier)) : kText, "%s", dispName);
                                    ImGui::TextDisabled("%s \xC2\xB7 %s (%s %d)",
                                                        it->klass.empty() ? TR(Checklist::CategoryName(cat)) : it->klass.c_str(),
                                                        TR(TierNameKey(it->tier)), TR("Tier"), it->tier);
                                    if (dStr[0])
                                        ImGui::TextColored(dNear ? kGold : kTextDim, "%s", dStr);
                                    if (hasCraftRec)
                                        DrawItemRecipeTooltipBody(it, craftEntry->recipes);
                                    ImGui::EndTooltip();
                                }
                                else if (actHov && !spoilHide)
                                {
                                    ImGui::BeginTooltip();
                                    if (isTrk) ImGui::TextUnformatted(TR("Untrack"));
                                    else if (hasNav) ImGui::TextUnformatted(TR("Guide on map"));
                                    else ImGui::TextUnformatted(IsWishlisted(it->key) ? TR("Remove from goals") : TR("Pin in goals"));
                                    ImGui::EndTooltip();
                                }
                                ImGui::PopID();
                            }
                        }
                        ImGui::PopStyleVar();
                    }
                }
                ImGui::EndChild();
                } // end normal catalog/history list
            }
            ImGui::PopTextWrapPos();
        }
        ImGui::EndChild();

        // --------------------------------------------------- COL 3: RIGHT DETAIL PANEL ---
        if (showRight)
        {
            ImGui::SameLine();
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * g_scale, 12.0f * g_scale));
            if (ImGui::BeginChild("##cc_right_detail", ImVec2(rightW, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding))
            {
                if (s_ccDetailScroll) { ImGui::SetScrollY(0.0f); s_ccDetailScroll = false; }
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 w0 = ImGui::GetWindowPos();
                const ImVec2 w1(w0.x + ImGui::GetWindowWidth(), w0.y + ImGui::GetWindowHeight());
                DrawBackdropGlow(dl, w0, w1);

                const float contentX0 = ImGui::GetCursorScreenPos().x;
                const float cardW = std::max(100.0f * g_scale, ImGui::GetContentRegionAvail().x - 2.0f * g_scale);
                const ImU32 cardNeutralBg = ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kElevatedBg);
                const ImU32 cardRecessedBg = ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kRecessedBg);
                const ImU32 cardHairline = ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kHairline);
                const ImU32 cardHairlineHi = ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kHairlineHi);
                auto drawHighContrastCard = [&](const char* title, ImVec4 barCol, const char* body, ImVec4 textCol = kText) {
                    if (!body || !body[0]) return;
                    const ImVec2 c0 = ImGui::GetCursorScreenPos();
                    const float innerPad = 14.0f * g_scale;
                    const float innerWrapW = std::max(80.0f * g_scale, cardW - innerPad * 2.0f);
                    dl->ChannelsSplit(2);
                    dl->ChannelsSetCurrent(1);
                    ImGui::Dummy(ImVec2(0, innerPad));
                    ImGui::SetCursorScreenPos(ImVec2(c0.x + innerPad, ImGui::GetCursorScreenPos().y));
                    ImGui::BeginGroup();
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerWrapW);
                    if (title && title[0])
                    {
                        if (g_fontSub) ImGui::PushFont(g_fontSub);
                        ImGui::TextColored(barCol, "%s", title);
                        if (g_fontSub) ImGui::PopFont();
                        ImGui::Dummy(ImVec2(0, 2 * g_scale));
                    }
                    ImGui::TextColored(textCol, "%s", body);
                    ImGui::PopTextWrapPos();
                    ImGui::EndGroup();
                    ImGui::Dummy(ImVec2(0, innerPad));
                    const ImVec2 c1(c0.x + cardW, ImGui::GetCursorScreenPos().y);
                    dl->ChannelsSetCurrent(0);
                    const ImU32 accentU32 = ImGui::ColorConvertFloat4ToU32(barCol);
                    ml::ui::Widgets::DrawTexturedSectionCard(dl, c0, c1, accentU32, g_scale);
                    dl->AddRectFilled(ImVec2(c0.x + 2.0f * g_scale, c0.y + 12.0f * g_scale),
                                      ImVec2(c0.x + 4.2f * g_scale, c1.y - 12.0f * g_scale), accentU32, 1.0f);
                    dl->ChannelsMerge();
                    ImGui::SetCursorScreenPos(ImVec2(c0.x, c1.y + 5 * g_scale));
                };

                auto renderCoordPinActions = [&](uint32_t entityKey, const char* dispName, const char* note,
                                                 bool hasRealLoc, bool hiddenBySpoilers, float px, float py, float pz,
                                                 const char* locTitle, const char* locSub, bool isNearWorld) {
                    int pinCountForKey = 0;
                    uint32_t firstPinForKey = 0;
                    bool followingThisKey = false;
                    const std::vector<MapPin> snap = MapPins::Snapshot();
                    for (const MapPin& mp : snap)
                    {
                        if (mp.itemKey == entityKey)
                        {
                            ++pinCountForKey;
                            if (!firstPinForKey) firstPinForKey = mp.id;
                            if (opt.followedPin == mp.id) followingThisKey = true;
                        }
                    }
                    // These two controls represent one navigation state. Treat
                    // either persisted half as active so an older unsynced
                    // session still displays both buttons consistently.
                    const bool isTrk = followingThisKey || (Checklist::TrackedKey() == entityKey);

                    static uint32_t  s_pinToastKey = 0;
                    static ULONGLONG s_pinToastAt  = 0;
                    static bool      s_pinToastGameOk = false;

                    auto pinWorld = [&](bool toggleOffIfPinned) {
                        if (toggleOffIfPinned && pinCountForKey > 0)
                        {
                            for (const MapPin& mp : snap)
                                if (mp.itemKey == entityKey) MapPins::RemovePin(mp.id);
                            if (followingThisKey) MapPins::FollowPin(0);
                            if (Checklist::TrackedKey() == entityKey) Checklist::SetTrackedKey(0);
                            if (isTrk) events::ClearWorldMapDestination();
                            s_pinToastKey = 0;
                            return;
                        }
                        if (!hasRealLoc) return;
                        uint32_t np = firstPinForKey;
                        if (np && isNearWorld)
                        {
                            MapPin existingPin{};
                            if (MapPins::FindPin(np, &existingPin))
                            {
                                const float dx = existingPin.x - px, dz = existingPin.z - pz;
                                if (dx * dx + dz * dz > 1600.0f) // replace stale off-origin pin with live true-world pos
                                {
                                    MapPins::RemovePin(np);
                                    np = 0;
                                }
                            }
                        }
                        if (!np)
                            np = MapPins::AddPin(px, py, pz, PinKind::Collectible, entityKey, dispName, note, 4.0f);
                        if (np)
                        {
                            MapPins::FollowPin(np);
                            Checklist::SetTrackedKey(entityKey);
                        }
                        const bool gameOk = events::SetWorldMapPin(px, py, pz, 0);
                        s_pinToastKey = entityKey;
                        s_pinToastAt = GetTickCount64();
                        s_pinToastGameOk = gameOk;
                    };
                    auto toggleNavigation = [&]() {
                        if (isTrk)
                        {
                            if (followingThisKey) MapPins::FollowPin(0);
                            if (Checklist::TrackedKey() == entityKey) Checklist::SetTrackedKey(0);
                        }
                        else pinWorld(false);
                    };

                    // Unified Location Card + compact Pin/Follow strip
                    if (hasRealLoc && locTitle && *locTitle)
                    {
                        const char* goBtnLbl = isTrk ? TR("Heading there") : TR("Go there");
                        const float goBtnH = 30.0f * g_scale;
                        const float goIcoGap = 15.0f * g_scale;
                        const ImVec2 goTs = ImGui::CalcTextSize(goBtnLbl);
                        const float goBtnW = std::max(106.0f * g_scale, goTs.x + goIcoGap + 22.0f * g_scale);
                        const float textXOff = 54.0f * g_scale;
                        const float rightPad = goBtnW + 24.0f * g_scale;

                        const ImVec2 lc0 = ImGui::GetCursorScreenPos();
                        const float lcW = cardW;
                        const float innerTextW = std::max(80.0f * g_scale, lcW - textXOff - rightPad);

                        dl->ChannelsSplit(2);
                        dl->ChannelsSetCurrent(1);

                        ImGui::SetCursorScreenPos(ImVec2(lc0.x + textXOff, lc0.y + 14.0f * g_scale));
                        ImGui::BeginGroup();
                        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerTextW);
                        ImGui::TextColored(kText, "%s", locTitle);
                        if (locSub && *locSub)
                        {
                            if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                            ImGui::TextColored(kTextDim, "%s", locSub);
                            if (g_fontSmall) ImGui::PopFont();
                        }
                        ImGui::PopTextWrapPos();
                        ImGui::EndGroup();

                        // Distance + direction or coordinates
                        char distLine[96] = "";
                        if (ls.hasPos)
                        {
                            char dStr[24];
                            FormatDist(hypotf(px - ls.playerX, pz - ls.playerZ), dStr, sizeof dStr);
                            snprintf(distLine, sizeof distLine, TR("%s straight-line from you (%s)"), dStr, CardinalDir(px - ls.playerX, pz - ls.playerZ));
                        }
                        else
                        {
                            snprintf(distLine, sizeof distLine, "[%.0f, %.0f]", px, pz);
                        }
                        const float distY = ImGui::GetCursorScreenPos().y + 2.0f * g_scale;
                        if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                        DrawMiniPin(dl, ImVec2(lc0.x + textXOff + 5.5f * g_scale, distY + ImGui::GetTextLineHeight() * 0.5f),
                                    5.4f * g_scale, ImGui::ColorConvertFloat4ToU32(isTrk ? kGood : kGoldDim));
                        dl->PushClipRect(ImVec2(lc0.x + textXOff + 13.0f * g_scale, distY - 2.0f),
                                         ImVec2(lc0.x + lcW - rightPad + 4.0f * g_scale, distY + ImGui::GetTextLineHeight() + 4.0f), true);
                        ImGui::SetCursorScreenPos(ImVec2(lc0.x + textXOff + 15.0f * g_scale, distY));
                        ImGui::TextColored(isTrk ? kGood : kGold, "%s", distLine);
                        dl->PopClipRect();
                        const float textBottom = distY + ImGui::GetTextLineHeight() + 14.0f * g_scale;
                        if (g_fontSmall) ImGui::PopFont();

                        const float minCardBottom = lc0.y + 72.0f * g_scale;
                        const ImVec2 lc1(lc0.x + lcW, std::max(minCardBottom, textBottom));

                        // Interactive right-side Go there / Heading there pill
                        const ImVec2 gb0(lc1.x - goBtnW - 14.0f * g_scale, (lc0.y + lc1.y - goBtnH) * 0.5f);
                        const ImVec2 gb1(gb0.x + goBtnW, gb0.y + goBtnH);
                        ImGui::SetCursorScreenPos(gb0);
                        ImGui::PushID(static_cast<int>(entityKey) + 53000);
                        if (ImGui::InvisibleButton("##go_there_card", ImVec2(goBtnW, goBtnH)))
                            toggleNavigation();
                        const bool goHov = ImGui::IsItemHovered();
                        ImGui::PopID();

                        const ImU32 gBg = isTrk
                            ? (goHov ? IM_COL32(52, 98, 66, 250) : IM_COL32(42, 82, 54, 245))
                            : (goHov ? IM_COL32(147, 19, 19, 252) : IM_COL32(118, 16, 20, 246));
                        dl->AddRectFilled(gb0, gb1, gBg, goBtnH * 0.5f);
                        dl->AddRect(gb0, gb1, isTrk ? IM_COL32(74, 198, 125, 215) : cardHairlineHi, goBtnH * 0.5f, 0, 1.0f);
                        const ImVec2 gIcoC(gb0.x + 15.0f * g_scale, gb0.y + goBtnH * 0.5f);
                        if (isTrk)
                        {
                            const float r = 4.8f * g_scale;
                            dl->AddLine(ImVec2(gIcoC.x - r * 0.7f, gIcoC.y), ImVec2(gIcoC.x - r * 0.1f, gIcoC.y + r * 0.55f), IM_COL32(226, 252, 238, 255), 1.9f);
                            dl->AddLine(ImVec2(gIcoC.x - r * 0.1f, gIcoC.y + r * 0.55f), ImVec2(gIcoC.x + r * 0.8f, gIcoC.y - r * 0.55f), IM_COL32(226, 252, 238, 255), 1.9f);
                        }
                        else
                        {
                            DrawMiniTarget(dl, gIcoC, 6.0f * g_scale, IM_COL32(246, 250, 252, 248));
                        }
                        dl->AddText(ImVec2(gb0.x + 11.0f * g_scale + goIcoGap, gb0.y + (goBtnH - goTs.y) * 0.5f),
                                    isTrk ? IM_COL32(224, 252, 236, 255) : IM_COL32(248, 250, 252, 252), goBtnLbl);

                        // Left circular emblem
                        const ImVec2 emC(lc0.x + 30.0f * g_scale, (lc0.y + lc1.y) * 0.5f);
                        dl->AddCircleFilled(emC, 15.0f * g_scale, isTrk ? IM_COL32(38, 72, 48, 230) : cardRecessedBg, 24);
                        if (isNearWorld) DrawMiniPin(dl, emC, 7.6f * g_scale, ImGui::ColorConvertFloat4ToU32(isTrk ? kGood : kGold));
                        else             DrawMiniChest(dl, emC, 11.2f * g_scale, ImGui::ColorConvertFloat4ToU32(isTrk ? kGood : kGold));

                        dl->ChannelsSetCurrent(0);
                        const ImU32 locAccent = isTrk ? IM_COL32(74, 198, 125, 255) : ImGui::ColorConvertFloat4ToU32(kGold);
                        ml::ui::Widgets::DrawTexturedSectionCard(dl, lc0, lc1, locAccent, g_scale);
                        if (isTrk)
                            dl->AddRectFilled(lc0, lc1, IM_COL32(26, 72, 44, 68), 3.0f * g_scale);
                        dl->ChannelsMerge();
                        ImGui::SetCursorScreenPos(ImVec2(lc0.x, lc1.y + 6.0f * g_scale));
                    }

                    // Compact Pin toggle row
                    {
                        const MapOverlayUtil::CatalogPinMode pinMode =
                            MapOverlayUtil::ResolveCatalogPinMode(hasRealLoc, pinCountForKey, hiddenBySpoilers);
                        const bool pinDisabled =
                            (pinMode == MapOverlayUtil::CatalogPinMode::BlockedBySpoilers ||
                             pinMode == MapOverlayUtil::CatalogPinMode::BlockedNoCoords);
                        char pinLbl[72];
                        if (pinCountForKey > 0) snprintf(pinLbl, sizeof pinLbl, TR("Pin on the game's map (%d)"), pinCountForKey);
                        else                    snprintf(pinLbl, sizeof pinLbl, "%s", TR("Pin on the game's map"));
                        if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                        const float pillH = 26.0f * g_scale;
                        const float icoGap = 14.0f * g_scale;
                        const ImVec2 tsPin = ImGui::CalcTextSize(pinLbl);
                        const float pwPin = std::min(cardW, tsPin.x + icoGap + 20.0f * g_scale);
                        {
                            const ImVec2 bp0 = ImGui::GetCursorScreenPos();
                            const ImVec2 bp1(bp0.x + pwPin, bp0.y + pillH);
                            ImGui::PushID(static_cast<int>(entityKey) + 51000);
                            ImGui::BeginDisabled(pinDisabled);
                            if (ImGui::InvisibleButton("##pin_world", ImVec2(pwPin, pillH)) && !pinDisabled)
                                pinWorld(true);
                            const bool hov = !pinDisabled && ImGui::IsItemHovered();
                            const ImU32 pBg = pinDisabled
                                ? IM_COL32(18, 20, 26, 170)
                                : (pinCountForKey > 0
                                    ? (hov ? IM_COL32(126, 86, 32, 245) : IM_COL32(102, 68, 24, 240))
                                    : (hov ? IM_COL32(132, 24, 24, 248) : cardRecessedBg));
                            const ImU32 pRim = pinDisabled
                                ? IM_COL32(137, 145, 160, 68)
                                : (hov ? ImGui::ColorConvertFloat4ToU32(kGold) : cardHairlineHi);
                            const ImU32 pIco = pinDisabled ? IM_COL32(142, 149, 162, 150) : IM_COL32(238, 232, 220, 240);
                            const ImU32 pTxt = pinDisabled ? IM_COL32(142, 149, 162, 175) : ImGui::ColorConvertFloat4ToU32(kText);
                            dl->AddRectFilled(bp0, bp1, pBg, 5.0f * g_scale);
                            dl->AddRect(bp0, bp1, pRim, 5.0f * g_scale, 0, 1.0f);
                            DrawMiniPin(dl, ImVec2(bp0.x + 14.0f * g_scale, bp0.y + pillH * 0.5f), 5.6f * g_scale, pIco);
                            dl->AddText(ImVec2(bp0.x + 10.0f * g_scale + icoGap, bp0.y + (pillH - tsPin.y) * 0.5f),
                                        pTxt, pinLbl);
                            ImGui::EndDisabled();
                            ImGui::PopID();
                        }
                        if (pinMode == MapOverlayUtil::CatalogPinMode::BlockedBySpoilers)
                        {
                            ImGui::Dummy(ImVec2(0, 2.0f * g_scale));
                            ImGui::PushTextWrapPos(0.0f);
                            ImGui::TextColored(ml::ui::Tokens::kMutedText, "%s",
                                               TR("Enable Spoilers in the top bar to reveal and pin catalog coordinates."));
                            ImGui::PopTextWrapPos();
                        }
                        else if (pinMode == MapOverlayUtil::CatalogPinMode::BlockedNoCoords)
                        {
                            ImGui::Dummy(ImVec2(0, 2.0f * g_scale));
                            ImGui::PushTextWrapPos(0.0f);
                            ImGui::TextColored(ml::ui::Tokens::kMutedText, "%s",
                                               TR("No catalog coordinates available (pinnable when detected nearby)."));
                            ImGui::PopTextWrapPos();
                        }
                        if (g_fontSmall) ImGui::PopFont();
                        ImGui::Dummy(ImVec2(0, 4.0f * g_scale));
                    }

                    if (s_pinToastKey == entityKey && (GetTickCount64() - s_pinToastAt) < 5000)
                    {
                        ImGui::TextColored(s_pinToastGameOk ? kGood : kWarn, "%s",
                                           s_pinToastGameOk ? TR("Pinned on World Map (known location)!")
                                                            : TR("Pinned in overlay (in-game map offline or no coordinates)"));
                        ImGui::Spacing();
                    }
                };

                const Checklist::ItemSetEntry* selSet   = !s_ccSelSetKey.empty() ? Checklist::FindSet(s_ccSelSetKey) : nullptr;
                const Checklist::MountEntry*   selMount = (s_ccSelKey && IsSynthMountKey(s_ccSelKey)) ? Checklist::FindMount(s_ccSelKey) : nullptr;
                const Checklist::PetEntry*     selPet   = (s_ccSelKey && IsSynthPetKey(s_ccSelKey)) ? Checklist::FindPet(s_ccSelKey) : nullptr;
                const Item*                    selItem  = (s_ccSelKey && !selMount && !selPet) ? ItemDb::Find(s_ccSelKey) : nullptr;

                if (selSet || selMount || selPet)
                {
                    const char* closeLbl = TR("Close");
                    const float closeW = ImGui::CalcTextSize(closeLbl).x + 22.0f * g_scale;
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextDisabled("%s", TR("Inspect item"));
                    ImGui::SameLine();
                    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), cardW - closeW + ImGui::GetStyle().WindowPadding.x));
                    if (PrettyButton(closeLbl, false, nullptr, 10.0f, 3.0f, 4.0f, nullptr, &kCrimson))
                    {
                        s_ccSelKey = 0;
                        s_ccSelSetKey.clear();
                    }
                    ImGui::Dummy(ImVec2(0, 2.0f * g_scale));
                }

                if (selSet)
                {
                    int ownCnt = 0;
                    for (uint32_t pk : selSet->itemKeys) if (Checklist::IsOwned(pk)) ++ownCnt;
                    const int tot = static_cast<int>(selSet->itemKeys.size());
                    const float frac = tot > 0 ? static_cast<float>(ownCnt) / static_cast<float>(tot) : 0.0f;

                    if (s_ccSetBack.valid && PrettyButton(TR("Back to item"), false, nullptr, 12.0f, 4.0f, 8.0f))
                    {
                        s_ccNav = s_ccSetBack.nav;
                        s_ccCat = s_ccSetBack.cat;
                        s_ccSub = s_ccSetBack.sub;
                        s_ccSelKey = s_ccSetBack.itemKey;
                        s_ccSelSetKey = s_ccSetBack.setKey;
                        memcpy(s_query, s_ccSetBack.query, sizeof s_query);
                        s_onlyMissing = s_ccSetBack.onlyMissing;
                        s_onlyNearby = s_ccSetBack.onlyNearby;
                        s_sortMode = s_ccSetBack.sortMode;
                        s_originFilter = s_ccSetBack.originFilter;
                        s_tierFilter = s_ccSetBack.tierFilter;
                        s_ccRestoreScrollY = s_ccSetBack.centerScrollY;
                        s_ccRestoreCenterScroll = (s_ccSetBack.nav == CcNavMode::Overview || s_ccSetBack.nav == CcNavMode::Category);
                        s_ccSetBack.valid = false;
                        s_ccSetFocusItemKey = 0;
                        s_ccDetailScroll = true;
                    }

                    const std::string& selSetDispName = SetDisplayName(*selSet);
                    const std::string& selSetDispEff  = SetDisplayEffect(*selSet);
                    ImGui::PushFont(g_fontHead);
                    ImGui::TextColored(kGold, "%s", selSetDispName.c_str());
                    ImGui::PopFont();
                    ImGui::TextColored(ownCnt >= tot ? kGood : kTextDim, "%d / %d  (%.0f %%)", ownCnt, tot, frac * 100.0f);

                    static std::string s_setPinMsg;
                    static ULONGLONG   s_setPinAt = 0;
                    if (ownCnt < tot)
                    {
                        ImGui::SameLine(0.0f, 12.0f * g_scale);
                        const ImVec4 pinFill(0.46f, 0.08f, 0.10f, 0.96f);
                        if (PrettyButton(TR("Pin missing on map"), true, &pinFill, 12.0f, 4.5f, 10.0f))
                        {
                            int pinnedCnt = 0;
                            uint32_t closestPin = 0;
                            uint32_t closestKey = 0;
                            float closestDist = FLT_MAX;
                            float clX = 0.0f, clY = 0.0f, clZ = 0.0f;
                            for (uint32_t pk : selSet->itemKeys)
                            {
                                if (Checklist::IsOwned(pk)) continue;
                                float px = 0.0f, py = 0.0f, pz = 0.0f;
                                bool hasC = false;
                                if (const loot::Nearby* nh = findNearByKey(pk))
                                {
                                    px = nh->x; py = nh->y; pz = nh->z; hasC = true;
                                }
                                else
                                {
                                    Checklist::ItemCoord sc;
                                    if (Checklist::CoordsOf(pk, &sc) && IsAcquireCoord(sc))
                                    {
                                        px = sc.x; py = sc.y; pz = sc.z; hasC = true;
                                    }
                                }
                                if (!hasC) continue;
                                const Item* pit = ItemDb::Find(pk);
                                const uint32_t pid = MapPins::AddPin(px, py, pz, PinKind::Collectible, pk,
                                                                     pit ? ItemDisplayName(pit) : selSetDispName.c_str(),
                                                                     selSetDispName.c_str(), 4.0f);
                                if (pid)
                                {
                                    ++pinnedCnt;
                                    const float d = ls.hasPos ? hypotf(px - ls.playerX, pz - ls.playerZ) : 0.0f;
                                    if (!closestPin || d < closestDist)
                                    {
                                        closestDist = d;
                                        closestPin = pid;
                                        closestKey = pk;
                                        clX = px; clY = py; clZ = pz;
                                    }
                                }
                            }
                            if (pinnedCnt > 0 && closestPin)
                            {
                                MapPins::FollowPin(closestPin);
                                Checklist::SetTrackedKey(closestKey);
                                events::SetWorldMapPin(clX, clY, clZ, 0);
                                char buf[96];
                                snprintf(buf, sizeof buf, TR("%d missing piece(s) pinned on map!"), pinnedCnt);
                                s_setPinMsg = buf;
                            }
                            else
                            {
                                s_setPinMsg = TR("No missing pieces with known coordinates in this set.");
                            }
                            s_setPinAt = GetTickCount64();
                        }
                        ImGui::SameLine(0.0f, 8.0f * g_scale);
                        if (PrettyButton(TR("GPS Route"), false, nullptr, 11.0f, 4.5f, 3.0f))
                        {
                            std::vector<RouteStop> setStops;
                            for (uint32_t pk : selSet->itemKeys)
                            {
                                if (Checklist::IsOwned(pk)) continue;
                                Checklist::ItemCoord sc{};
                                float sx = 0.0f, sy = 0.0f, sz = 0.0f;
                                bool hasC = false;
                                if (const loot::Nearby* nh = findNearByKey(pk)) { sx = nh->x; sy = nh->y; sz = nh->z; hasC = true; }
                                else if (Checklist::CoordsOf(pk, &sc) && IsAcquireCoord(sc)) { sx = sc.x; sy = sc.y; sz = sc.z; hasC = true; }
                                if (!hasC) continue;
                                const Item* pit = ItemDb::Find(pk);
                                setStops.push_back({ pk, sx, sy, sz, pit ? std::string(ItemDisplayName(pit)) : selSetDispName });
                            }
                            StartChainRoute(selSetDispName.c_str(), std::move(setStops), ls.playerX, ls.playerZ, ls.hasPos);
                        }
                        ImGui::SameLine(0.0f, 8.0f * g_scale);
                        const ImVec4 goalSetFill(0.46f, 0.22f, 0.08f, 0.96f);
                        if (PrettyButton(TR("Plan Full Set"), false, &goalSetFill, 12.0f, 4.5f, 10.0f))
                        {
                            int added = 0;
                            for (uint32_t pk : selSet->itemKeys)
                            {
                                if (!Checklist::IsOwned(pk) && AddWishlistGoal(pk, 1))
                                    ++added;
                            }
                            char gbuf[96];
                            if (added > 0) snprintf(gbuf, sizeof gbuf, TR("Set planned: %d missing piece(s) added to Goals!"), added);
                            else           snprintf(gbuf, sizeof gbuf, "%s", TR("All missing pieces are already in Goals."));
                            s_setPinMsg = gbuf;
                            s_setPinAt = GetTickCount64();
                        }
                    }
                    if (!s_setPinMsg.empty() && (GetTickCount64() - s_setPinAt) < 5000)
                        ImGui::TextColored(kGold, "%s", s_setPinMsg.c_str());

                    ImGui::Spacing();
                    if (!selSetDispEff.empty())
                    {
                        Section(TR("Set bonuses & effects"));
                        const std::string effectText = CleanGameKeyHints(selSetDispEff, true);
                        drawHighContrastCard(nullptr, kGold, effectText.c_str(), kText);
                    }

                    // Full Set Crafting Materials & Cost Summary (#6)
                    {
                        Recipes::BuildIndex();
                        std::vector<std::pair<uint32_t, int>> setTargets;
                        int craftableMissing = 0;
                        int totalMissing = 0;
                        long long missingSellVal = 0;
                        for (uint32_t pk : selSet->itemKeys)
                        {
                            if (Checklist::IsOwned(pk)) continue;
                            ++totalMissing;
                            if (const Item* pi = ItemDb::Find(pk))
                                if (pi->value > 0) missingSellVal += pi->value;
                            const Recipes::Entry* re = Recipes::Find(pk);
                            if (re && !re->parsed.empty() && !re->parsed[0].ings.empty())
                            {
                                ++craftableMissing;
                                setTargets.emplace_back(pk, 1);
                            }
                        }
                        CraftGraph::Limits setLim{};
                        setLim.maxDepth = s_expandSubRecipes ? 4 : 1;
                        setLim.includeSatisfied = true;
                        const std::vector<CraftGraph::RawNeed> setRaw = CraftGraph::BuildBatchLive(setTargets, setLim);
                        std::vector<GoalAggMat> setMats;
                        setMats.reserve(setRaw.size());
                        for (const CraftGraph::RawNeed& r : setRaw)
                            setMats.push_back({ r.key, r.tagSpec, r.name, static_cast<int>(std::min<long long>(r.need, INT_MAX)) });
                        if (totalMissing > 0 && !setMats.empty())
                        {
                            long long setMatCost = 0;
                            int matsReady = 0;
                            for (const GoalAggMat& gm : setMats)
                            {
                                if (gm.key)
                                {
                                    if (const Item* gi = ItemDb::Find(gm.key))
                                        if (gi->value > 0) setMatCost += gi->value * gm.need;
                                }
                                if (OwnedIngredientCount(gm.key, gm.tagSpec) >= gm.need) ++matsReady;
                            }
                            Section(TR("Full Set Crafting Economy"));
                            ml::ui::Widgets::SectionCardBegin("set_craft_econ", nullptr, nullptr, g_fontSub, g_scale);
                            ImGui::TextColored(kGold, TR("Craftable missing: %d/%d  |  Mats ready: %d/%zu  |  Est. material value: %lld copper"),
                                               craftableMissing, totalMissing, matsReady, setMats.size(), setMatCost);
                            if (missingSellVal > 0 && setMatCost > 0)
                                ImGui::TextDisabled(TR("Missing gear list price: %lld copper (Craft delta: %+lld)"),
                                                    missingSellVal, missingSellVal - setMatCost);
                            const size_t showN = std::min<size_t>(8, setMats.size());
                            for (size_t smi = 0; smi < showN; ++smi)
                            {
                                const GoalAggMat& gm = setMats[smi];
                                const long long have = OwnedIngredientCount(gm.key, gm.tagSpec);
                                const bool ok = (have >= gm.need);
                                ImGui::TextColored(ok ? kGood : kWarn, "  %s: %lld / %d", gm.name.c_str(), have, gm.need);
                            }
                            if (setMats.size() > showN)
                                ImGui::TextDisabled("  +%zu %s", setMats.size() - showN, TR("more"));
                            ml::ui::Widgets::SectionCardEnd(g_scale);
                        }
                    }

                    Section(TR("Pieces in this set"));
                    for (uint32_t pk : selSet->itemKeys)
                    {
                        const Item* pit = ItemDb::Find(pk);
                        if (!pit) continue;
                        const bool pOwned = Checklist::IsOwned(pk);
                        const bool pSpoil = (opt.noSpoilers && !pOwned);
                        const bool cameFromThisPiece = (pk == s_ccSetFocusItemKey);
                        ImGui::PushID(static_cast<int>(pk) + 41000);
                        const float ch = 60.0f * g_scale;
                        const ImVec2 p0 = ImGui::GetCursorScreenPos();
                        const ImVec2 p1(p0.x + ImGui::GetContentRegionAvail().x, p0.y + ch);
                        if (ImGui::InvisibleButton("##set_piece", ImVec2(p1.x - p0.x, ch)))
                        {
                            s_ccSelKey = pk;
                            s_ccSelSetKey.clear();
                            s_ccDetailScroll = true;
                        }
                        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) Checklist::CycleManual(pk);
                        const bool hov = ImGui::IsItemHovered();
                        dl->AddRectFilled(p0, p1, cameFromThisPiece ? IM_COL32(76, 57, 22, 245) : (hov ? IM_COL32(42, 36, 26, 235) : IM_COL32(21, 20, 25, 238)), 6.0f);
                        dl->AddRect(p0, p1, (hov || cameFromThisPiece) ? ImGui::ColorConvertFloat4ToU32(kGold) : (pOwned ? TierColor(pit->tier) : IM_COL32(134, 118, 91, 150)), 6.0f, 0, cameFromThisPiece ? 2.2f : 1.0f);
                        const float ir = 22.0f * g_scale;
                        const ImVec2 ic(p0.x + 28 * g_scale, p0.y + ch * 0.5f);
                        DrawKeyVisual(dl, ImVec2(ic.x - ir, ic.y - ir), ImVec2(ic.x + ir, ic.y + ir), pk,
                                      ChecklistCat::Gear, TierColor(pit->tier), pit, true, pOwned, 5.0f, 1.0f, pSpoil);
                        dl->AddText(ImVec2(p0.x + 58 * g_scale, p0.y + 10 * g_scale),
                                    (!pSpoil && pit->tier >= 2) ? TierColor(pit->tier) : ImGui::ColorConvertFloat4ToU32(kText),
                                    pSpoil ? "???" : ItemDisplayName(pit));
                        dl->AddText(ImVec2(p0.x + 58 * g_scale, p0.y + 33 * g_scale), ImGui::ColorConvertFloat4ToU32(kTextDim),
                                    pit->klass.empty() ? "-" : pit->klass.c_str());
                        DrawCheckBadge(dl, ImVec2(p1.x - 18 * g_scale, p0.y + ch * 0.5f), 9.5f * g_scale, pOwned, false);
                        ImGui::PopID();
                        ImGui::Dummy(ImVec2(0, 4 * g_scale));
                    }
                }
                else if (selMount || selPet)
                {
                    const uint32_t ek = selMount ? selMount->synthKey : selPet->synthKey;
                    const bool owned = Checklist::IsOwned(ek);
                    const bool spoilHide = (opt.noSpoilers && !owned);
                    const bool isPtMp = IsPtLang();
                    const LocPack::MountLoc* mlMp = selMount ? LocPack::FindMount(selMount->synthKey) : nullptr;
                    const LocPack::PetLoc*   plMp = selPet   ? LocPack::FindPet(selPet->synthKey)     : nullptr;
                    const std::string rawName = selMount ? MountDisplayName(*selMount) : PetDisplayName(*selPet);
                    const char* dispName = spoilHide ? "???" : rawName.c_str();
                    const std::string rawDesc = selMount
                        ? ((mlMp && !mlMp->desc.empty()) ? mlMp->desc : (isPtMp ? selMount->descPtBr : std::string()))
                        : ((plMp && !plMp->desc.empty()) ? plMp->desc : (isPtMp ? selPet->descPtBr : std::string()));
                    const bool legendaryMount = selMount && Checklist::IsLegendaryMount(*selMount);
                    const std::string mpFam = selMount
                        ? ((mlMp && !mlMp->family.empty()) ? mlMp->family : (isPtMp ? selMount->familyPtBr : std::string()))
                        : std::string();
                    const std::string mpReg = selPet
                        ? ((plMp && !plMp->region.empty()) ? plMp->region : (isPtMp ? selPet->regionPtBr : std::string()))
                        : std::string();
                    const std::string subLbl = selMount
                        ? mpFam
                        : (std::string((selPet->category == "dog") ? TR("Dogs") : (selPet->category == "cat") ? TR("Cats") : (selPet->category == "bird") ? TR("Birds") : TR("Others"))
                           + (!mpReg.empty() ? ("  \xC2\xB7  " + mpReg) : std::string()));

                    const ImVec2 sc0 = ImGui::GetCursorScreenPos();
                    const float thumb = 94.0f * g_scale;
                    dl->ChannelsSplit(2);
                    dl->ChannelsSetCurrent(1);
                    const float heroPadX = 24.0f * g_scale;
                    const float heroPadY = 20.0f * g_scale;
                    const ImVec2 hp(sc0.x + heroPadX, sc0.y + heroPadY), hp1(hp.x + thumb, hp.y + thumb);
                    ImGui::SetCursorScreenPos(ImVec2(hp1.x + 14.0f * g_scale, sc0.y + heroPadY));
                    ImGui::BeginGroup();
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::max(70.0f * g_scale, (sc0.x + cardW - heroPadX) - ImGui::GetCursorScreenPos().x));
                    ImGui::PushFont(g_fontHead);
                    ImGui::TextColored(kText, "%s", dispName);
                    ImGui::PopFont();
                    ImGui::TextColored(kGold, "%s", subLbl.c_str());
                    const std::string mpStats = selMount
                        ? ((mlMp && !mlMp->stats.empty()) ? mlMp->stats : (isPtMp ? selMount->statsLine : std::string()))
                        : std::string();
                    if (!mpStats.empty() && !spoilHide)
                        ImGui::TextColored(kTextDim, "%s", mpStats.c_str());
                    ImGui::PopTextWrapPos();
                    ImGui::EndGroup();
                    const ImVec2 sc1(sc0.x + cardW, std::max(sc0.y + thumb + heroPadY * 2.0f, ImGui::GetItemRectMax().y + heroPadY));
                    dl->ChannelsSetCurrent(0);
                    const ImU32 mpHeroCol = legendaryMount ? TierColor(5) : ImGui::ColorConvertFloat4ToU32(kGoldDim);
                    ml::ui::Widgets::DrawTexturedRarityCardBg(dl, sc0, sc1, mpHeroCol, spoilHide ? ml::ui::Sigil::None : ml::ui::Sigil::MountsPets, g_scale, owned);
                    dl->AddRectFilled(hp, hp1, IM_COL32(14, 15, 17, 245), 7.0f);
                    dl->AddRect(hp, hp1, legendaryMount ? TierColor(5) : ImGui::ColorConvertFloat4ToU32(kGoldDim), 7.0f, 0, 2.0f);
                    DrawKeyVisual(dl, ImVec2(hp.x + 3, hp.y + 3), ImVec2(hp1.x - 3, hp1.y - 3), ek,
                                  ChecklistCat::MountsPets, legendaryMount ? TierColor(5) : ImGui::ColorConvertFloat4ToU32(kGold), nullptr, false, owned, 6.0f, 1.0f, spoilHide);
                    dl->ChannelsMerge();
                    ImGui::SetCursorScreenPos(ImVec2(sc0.x, sc1.y + 10 * g_scale));

                    if (!rawDesc.empty() && !spoilHide)
                        drawHighContrastCard(nullptr, kGoldDim, rawDesc.c_str(), kText);

                    // Collection status banner
                    {
                        const ImVec2 st0 = ImGui::GetCursorScreenPos();
                        const float stH = 48.0f * g_scale;
                        const ImVec2 st1(st0.x + cardW, st0.y + stH);
                        dl->AddRectFilled(st0, st1, owned ? IM_COL32(24, 47, 32, 236) : IM_COL32(39, 30, 31, 236), 7.0f * g_scale);
                        dl->AddRect(st0, st1, owned ? IM_COL32(74, 198, 125, 175) : IM_COL32(134, 118, 91, 160), 7.0f);
                        const char* btnLbl = owned ? TR("Remove / Toggle") : TR("Add to my collection");
                        const float btnW = ImGui::CalcTextSize(btnLbl).x + 24 * g_scale;
                        dl->PushClipRect(ImVec2(st0.x + 12 * g_scale, st0.y), ImVec2(st1.x - btnW - 18 * g_scale, st1.y), true);
                        dl->AddText(ImVec2(st0.x + 16 * g_scale, st0.y + (stH - ImGui::GetTextLineHeight()) * 0.5f),
                                    owned ? ImGui::ColorConvertFloat4ToU32(kGoodText) : ImGui::ColorConvertFloat4ToU32(kGold),
                                    owned ? TR("In your collection") : TR("Not found yet"));
                        dl->PopClipRect();
                        ImGui::SetCursorScreenPos(ImVec2(st1.x - btnW - 10 * g_scale, st0.y + (stH - 29 * g_scale) * 0.5f));
                        const ImVec4 tgFill = owned ? ImVec4(0.46f, 0.06f, 0.08f, 1.0f) : ImVec4(0.18f, 0.44f, 0.25f, 1.0f);
                        if (PrettyButton(btnLbl, true, &tgFill, 12.0f, 5.5f, 11.0f)) Checklist::CycleManual(ek);
                        ImGui::SetCursorScreenPos(ImVec2(st0.x, st1.y + 10 * g_scale));
                    }

                    if (!spoilHide)
                    {
                        if (selPet)
                        {
                            const std::string& pTip   = (plMp && !plMp->tip.empty())     ? plMp->tip     : (isPtMp ? selPet->tipPtBr        : std::string());
                            const std::string& pFood  = (plMp && !plMp->favFood.empty()) ? plMp->favFood : (isPtMp ? selPet->favFoodPtBr    : std::string());
                            const std::string& pTrust = (plMp && !plMp->trust.empty())   ? plMp->trust   : (isPtMp ? selPet->trustItemsPtBr : std::string());
                            if (!pTip.empty())
                                drawHighContrastCard(TR("Tip"), kDanger, pTip.c_str(), kText);
                            if (!pFood.empty())
                                drawHighContrastCard(TR("Favorite food"), kGold, pFood.c_str(), kGood);
                            if (!pTrust.empty())
                                drawHighContrastCard(TR("Trust items"), ImVec4(0.55f, 0.85f, 0.95f, 1.0f), pTrust.c_str(), kText);
                        }
                        else if (selMount)
                        {
                            const std::string& mTrust = (mlMp && !mlMp->trust.empty()) ? mlMp->trust : (isPtMp ? selMount->trustItems : std::string());
                            if (!mTrust.empty())
                                drawHighContrastCard(TR("Trust items"), ImVec4(0.55f, 0.85f, 0.95f, 1.0f), mTrust.c_str(), kText);
                        }
                    }

                    Section(TR("Where to get it"));
                    const bool rawHasLoc = selMount ? selMount->hasCoord : selPet->hasCoord;
                    const bool hasLoc = rawHasLoc && !spoilHide;
                    const bool hiddenBySpoilers = rawHasLoc && spoilHide;
                    const float lx = selMount ? selMount->x : selPet->x;
                    const float ly = selMount ? selMount->y : selPet->y;
                    const float lz = selMount ? selMount->z : selPet->z;
                    const std::string& cname = selMount ? selMount->coordName : selPet->coordName;
                    renderCoordPinActions(ek, dispName, subLbl.c_str(), hasLoc, hiddenBySpoilers,
                                          hasLoc ? lx : 0.0f,
                                          hasLoc ? ly : 0.0f,
                                          hasLoc ? lz : 0.0f,
                                          hasLoc ? cname.c_str() : nullptr, nullptr, false);
                    const std::string& steps = selMount ? selMount->howToObtain : selPet->howToObtain;
                    if (!steps.empty() && !spoilHide)
                    {
                        size_t pos = 0;
                        while (pos < steps.size())
                        {
                            size_t bar = steps.find('|', pos);
                            if (bar == std::string::npos) bar = steps.size();
                            const std::string seg = steps.substr(pos, bar - pos);
                            pos = (bar < steps.size()) ? (bar + 1) : bar;
                            drawHighContrastCard(TR("How to obtain"), kGold, seg.c_str(), kText);
                        }
                    }
                }
                else if (!selItem)
                {
                    ImGui::Dummy(ImVec2(0, 18 * g_scale));
                    const ImVec2 cp(w0.x + ImGui::GetWindowWidth() * 0.5f, ImGui::GetCursorScreenPos().y + 22 * g_scale);
                    DrawOrnamentDiamond(dl, cp, 24 * g_scale, ImGui::ColorConvertFloat4ToU32(kGoldDim));
                    ImGui::Dummy(ImVec2(0, 56 * g_scale));

                    ImGui::PushFont(g_fontHead);
                    const char* emptyTitle = TR("Choose a piece or a collection");
                    const ImVec2 ets = ImGui::CalcTextSize(emptyTitle);
                    ImGui::SetCursorPosX(std::max(ImGui::GetStyle().WindowPadding.x, (ImGui::GetWindowWidth() - ets.x) * 0.5f));
                    ImGui::TextColored(kText, "%s", emptyTitle);
                    ImGui::PopFont();
                    ImGui::TextWrapped("%s", TR("Its details card appears here: where to find it, stats and a button to pin or navigate straight to it."));
                    ImGui::Dummy(ImVec2(0, 14 * g_scale));

                    CollectionSection(TR("Next missing nearby"));
                    int shown = 0;
                    for (size_t i = 0; i < s_ovNearSlots.size() && shown < 5; ++i)
                    {
                        const loot::Nearby* nh = &s_ovNearSlots[i];
                        const Item* ni = ItemDb::Find(nh->itemKey);
                        if (!IsPopInGearItem(ni)) continue;
                        const bool owned = Checklist::IsOwned(ni->key);
                        const bool nSpoil = (opt.noSpoilers && !owned);
                        ImGui::PushID(static_cast<int>(ni->key) + 6000);
                        const float ch = 60.0f * g_scale;
                        const ImVec2 p0 = ImGui::GetCursorScreenPos();
                        const ImVec2 p1(p0.x + cardW, p0.y + ch);
                        if (ImGui::InvisibleButton("##rc_near", ImVec2(cardW, ch))) { s_ccSelKey = ni->key; s_ccSelSetKey.clear(); s_ccDetailScroll = true; }
                        const bool hov = ImGui::IsItemHovered();
                        dl->AddRectFilled(p0, p1, hov ? IM_COL32(42, 36, 26, 232) : IM_COL32(21, 20, 25, 232), 6.0f);
                        dl->AddRect(p0, p1, hov ? ImGui::ColorConvertFloat4ToU32(kGold) : IM_COL32(134, 118, 91, 155), 6.0f);
                        {
                            const float ir = 21.0f * g_scale;
                            const ImVec2 ic(p0.x + 28 * g_scale, p0.y + ch * 0.5f);
                            DrawItemVisual(dl, ImVec2(ic.x - ir, ic.y - ir), ImVec2(ic.x + ir, ic.y + ir),
                                           Checklist::CategoryOf(*ni), TierColor(ni->tier), ni, true, owned, 5.0f, 1.0f, nSpoil);
                        }
                        dl->PushClipRect(ImVec2(p0.x + 54 * g_scale, p0.y), ImVec2(p1.x - 32 * g_scale, p1.y), true);
                        dl->AddText(ImVec2(p0.x + 56 * g_scale, p0.y + 9 * g_scale), ImGui::ColorConvertFloat4ToU32(kText),
                                    nSpoil ? "???" : ItemDisplayName(ni));
                        char sub[96];
                        snprintf(sub, sizeof sub, "%s  \xC2\xB7  %.0f m", ni->klass.empty() ? "-" : FriendlyTagName(ni->klass).c_str(), nh->dist);
                        dl->AddText(ImVec2(p0.x + 56 * g_scale, p0.y + 32 * g_scale), ImGui::ColorConvertFloat4ToU32(kGoldDim), sub);
                        dl->PopClipRect();
                        DrawCheckBadge(dl, ImVec2(p1.x - 18 * g_scale, p0.y + ch * 0.5f), 9.5f * g_scale, owned, false);
                        ImGui::PopID();
                        ImGui::Dummy(ImVec2(0, 4 * g_scale));
                        ++shown;
                    }
                    if (shown == 0) ImGui::TextDisabled(TR("No Set or Tier 3+ equipment nearby."));
                }
                else
                {
                    const CheckEntryState es = Checklist::StateOf(selItem->key);
                    const bool owned = es.IsOwned();
                    const bool spoilHide = (opt.noSpoilers && !owned);
                    const ChecklistCat cat = Checklist::CategoryOf(*selItem);
                    const char* dispName = spoilHide ? "???" : ItemDisplayName(selItem);
                    const loot::Nearby* nearHit = findNearByKey(selItem->key);
                    if (!nearHit)
                    {
                        const loot::Nearby* ov = findOvSlotByKey(selItem->key);
                        if (ov && ov->eid) nearHit = ov; // only live rows count as scanner detections
                    }
                    Checklist::ItemCoord staticCoord;
                    const bool rawHasStaticCoord = Checklist::CoordsOf(selItem->key, &staticCoord);
                    const bool hasStaticCoord = !spoilHide && rawHasStaticCoord;

                    // Top Item Hero Card (engraved obsidian + category sigil + 9-slice filigree + Close button)
                    const ImVec2 sc0 = ImGui::GetCursorScreenPos();
                    const float thumb = 82.0f * g_scale;
                    const char* closeLbl = TR("Close");
                    if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                    const float closeW = ImGui::CalcTextSize(closeLbl).x + 18.0f * g_scale;
                    if (g_fontSmall) ImGui::PopFont();

                    const float heroPadX = 24.0f * g_scale;
                    const float heroPadY = 20.0f * g_scale;
                    dl->ChannelsSplit(2);
                    dl->ChannelsSetCurrent(1);
                    const ImVec2 hp(sc0.x + heroPadX, sc0.y + heroPadY);
                    const ImVec2 hp1(hp.x + thumb, hp.y + thumb);

                    const float closeX = sc0.x + cardW - closeW - heroPadX;
                    ImGui::SetCursorScreenPos(ImVec2(closeX, sc0.y + heroPadY));
                    if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                    ImGui::PushID(static_cast<int>(selItem->key) + 31000);
                    if (PrettyButton(closeLbl, false, nullptr, 8.0f, 2.5f, 4.0f, nullptr, &kCrimson))
                    {
                        s_ccSelKey = 0;
                        s_ccSelSetKey.clear();
                    }
                    ImGui::PopID();
                    if (g_fontSmall) ImGui::PopFont();

                    const float textStartX = hp1.x + 14.0f * g_scale;
                    const float titleMaxW = std::max(70.0f * g_scale, closeX - textStartX - 8.0f * g_scale);
                    ImGui::SetCursorScreenPos(ImVec2(textStartX, sc0.y + heroPadY));
                    ImGui::BeginGroup();
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + titleMaxW);
                    ImGui::PushFont(g_fontHead);
                    ImGui::TextColored(kText, "%s", dispName);
                    ImGui::PopFont();
                    ImGui::PopTextWrapPos();

                    // Metadata & status badges in g_fontSmall
                    ImGui::Dummy(ImVec2(0, 3.0f * g_scale));
                    if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                    const float badgeMaxX = sc0.x + cardW - heroPadX;
                    auto drawMetaBadge = [&](const char* txt, ImU32 bgCol, ImU32 bdCol, ImVec4 txtCol, bool trySameLine) {
                        const ImVec2 tsz = ImGui::CalcTextSize(txt);
                        const float bw = tsz.x + 14.0f * g_scale;
                        const float bh = tsz.y + 6.0f * g_scale;
                        if (trySameLine && ImGui::GetItemRectMax().x + bw + 6.0f * g_scale <= badgeMaxX)
                            ImGui::SameLine(0.0f, 6.0f * g_scale);
                        const ImVec2 b0 = ImGui::GetCursorScreenPos();
                        const ImVec2 b1(b0.x + bw, b0.y + bh);
                        ImGui::Dummy(ImVec2(bw, bh));
                        dl->AddRectFilled(b0, b1, bgCol, 4.0f * g_scale);
                        dl->AddRect(b0, b1, bdCol, 4.0f * g_scale, 0, 1.0f);
                        dl->AddText(ImVec2(b0.x + 7.0f * g_scale, b0.y + 3.0f * g_scale),
                                    ImGui::ColorConvertFloat4ToU32(txtCol), txt);
                    };
                    bool hasPrevBadge = false;
                    if (!spoilHide)
                    {
                        char tierBuf[64];
                        snprintf(tierBuf, sizeof tierBuf, "%s  \xC2\xB7  %s %d", TR(TierNameKey(selItem->tier)), TR("Tier"), selItem->tier);
                        drawMetaBadge(tierBuf, TierTintAlpha(selItem->tier, 36), TierTintAlpha(selItem->tier, 150),
                                      ImGui::ColorConvertU32ToFloat4(TierColor(selItem->tier)), false);
                        hasPrevBadge = true;
                    }
                    const std::string kindStr = selItem->klass.empty()
                        ? std::string(TR(Checklist::CategoryName(cat)))
                        : FriendlyTagName(selItem->klass);
                    drawMetaBadge(kindStr.c_str(), cardRecessedBg, cardHairline, kTextDim, hasPrevBadge);
                    const char* ownLbl = owned ? TR("In your collection") : TR("Not found yet");
                    drawMetaBadge(ownLbl,
                                  owned ? IM_COL32(28, 62, 40, 220) : IM_COL32(48, 36, 26, 210),
                                  owned ? IM_COL32(74, 198, 125, 165) : cardHairlineHi,
                                  owned ? kGoodText : kGold, true);
                    if (g_fontSmall) ImGui::PopFont();
                    ImGui::EndGroup();

                    const ImVec2 sc1(sc0.x + cardW, std::max(sc0.y + thumb + heroPadY * 2.0f, ImGui::GetItemRectMax().y + heroPadY));
                    dl->ChannelsSetCurrent(0);
                    const ImU32 heroCol = spoilHide ? IM_COL32(110, 98, 82, 200) : TierColor(selItem->tier);
                    const int heroSigil = spoilHide ? -1 : ItemSigilType(*selItem);
                    ml::ui::Widgets::DrawTexturedRarityCardBg(dl, sc0, sc1, heroCol, heroSigil, g_scale, owned);
                    dl->AddCircleFilled(ImVec2(hp.x + thumb * 0.5f, hp.y + thumb * 0.5f), thumb * 0.58f,
                                        spoilHide ? IM_COL32(30, 30, 32, 140) : TierTintAlpha(selItem->tier, 28), 32);
                    dl->AddRectFilled(hp, hp1, IM_COL32(12, 14, 18, 225), 6.0f * g_scale);
                    dl->AddRect(hp, hp1, spoilHide ? cardHairlineHi : TierColor(selItem->tier), 6.0f * g_scale, 0, 1.8f);
                    DrawItemVisual(dl, ImVec2(hp.x + 3, hp.y + 3), ImVec2(hp1.x - 3, hp1.y - 3), cat,
                                   owned ? ImGui::ColorConvertFloat4ToU32(kGold) : TierColor(selItem->tier),
                                   selItem, false, owned, 5.0f, 1.0f, spoilHide);
                    dl->ChannelsMerge();
                    ImGui::SetCursorScreenPos(ImVec2(sc0.x, sc1.y + 10 * g_scale));

                    const std::string& lore = ItemLoreDesc(selItem->key);
                    if (!lore.empty() && !spoilHide)
                    {
                        const ImVec2 lc0 = ImGui::GetCursorScreenPos();
                        const float lPad = 14.0f * g_scale;
                        const float lWrapW = std::max(80.0f * g_scale, cardW - lPad * 2.0f);
                        dl->ChannelsSplit(2);
                        dl->ChannelsSetCurrent(1);
                        ImGui::Dummy(ImVec2(0, lPad));
                        ImGui::SetCursorScreenPos(ImVec2(lc0.x + lPad, ImGui::GetCursorScreenPos().y));
                        ImGui::BeginGroup();
                        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + lWrapW);
                        ImGui::TextColored(kTextDim, "%s", lore.c_str());
                        ImGui::PopTextWrapPos();
                        ImGui::EndGroup();
                        ImGui::Dummy(ImVec2(0, lPad));
                        const ImVec2 lc1(lc0.x + cardW, ImGui::GetCursorScreenPos().y);
                        dl->ChannelsSetCurrent(0);
                        ml::ui::Widgets::DrawTexturedSectionCard(dl, lc0, lc1, cardHairlineHi, g_scale);
                        dl->ChannelsMerge();
                        ImGui::SetCursorScreenPos(ImVec2(lc0.x, lc1.y + 10 * g_scale));
                    }

                    // If item belongs to an Armor Set, show an interactive shortcut banner straight to that Set
                    if (!spoilHide)
                    {
                        if (const Checklist::ItemSetEntry* itemSet = FindSetForItem(selItem->key))
                        {
                            int setOwned = 0;
                            for (uint32_t pk : itemSet->itemKeys)
                                if (Checklist::IsOwned(pk)) ++setOwned;
                            const ImVec2 sb0 = ImGui::GetCursorScreenPos();
                            const float sbH = 38.0f * g_scale;
                            const ImVec2 sb1(sb0.x + cardW, sb0.y + sbH);
                            ImGui::PushID(static_cast<int>(selItem->key) + 33000);
                            if (ImGui::InvisibleButton("##goto_set", ImVec2(cardW, sbH)))
                            {
                                s_ccSetBack.valid = true;
                                s_ccSetBack.nav = s_ccNav;
                                s_ccSetBack.cat = s_ccCat;
                                s_ccSetBack.sub = s_ccSub;
                                s_ccSetBack.itemKey = s_ccSelKey;
                                s_ccSetBack.setKey = s_ccSelSetKey;
                                memcpy(s_ccSetBack.query, s_query, sizeof s_query);
                                s_ccSetBack.onlyMissing = s_onlyMissing;
                                s_ccSetBack.onlyNearby = s_onlyNearby;
                                s_ccSetBack.sortMode = s_sortMode;
                                s_ccSetBack.originFilter = s_originFilter;
                                s_ccSetBack.tierFilter = s_tierFilter;
                                s_ccSetBack.centerScrollY = (s_ccNav == CcNavMode::Overview) ? s_ccOverviewScrollY :
                                                             (s_ccNav == CcNavMode::Category) ? s_ccItemsScrollY : 0.0f;
                                s_ccSetFocusItemKey = selItem->key;
                                s_ccNav = CcNavMode::Category;
                                s_ccCat = static_cast<int>(ChecklistCat::Gear);
                                s_ccSub = -2;
                                s_ccSelSetKey = itemSet->setKey;
                                s_ccSelKey = 0;
                                s_query[0] = 0;
                                s_onlyMissing = 0;
                                s_ccScrollToSet = true;
                                s_ccDetailScroll = true;
                            }
                            const bool sHov = ImGui::IsItemHovered();
                            dl->AddRectFilled(sb0, sb1, sHov ? IM_COL32(50, 42, 28, 235) : cardNeutralBg, 6.0f * g_scale);
                            dl->AddRect(sb0, sb1, sHov ? ImGui::ColorConvertFloat4ToU32(kGold) : cardHairlineHi, 6.0f * g_scale);
                            char sbTxt[128];
                            snprintf(sbTxt, sizeof sbTxt, TR("Set piece: %s (%d/%d)"), SetDisplayName(*itemSet).c_str(), setOwned, static_cast<int>(itemSet->itemKeys.size()));
                            const char* vLbl = TR("View Set");
                            const ImVec2 vsz = ImGui::CalcTextSize(vLbl);
                            const float rightTagW = vsz.x + 22 * g_scale;
                            dl->PushClipRect(ImVec2(sb0.x + 12 * g_scale, sb0.y), ImVec2(sb1.x - rightTagW - 12 * g_scale, sb1.y), true);
                            dl->AddText(ImVec2(sb0.x + 14 * g_scale, sb0.y + (sbH - ImGui::GetTextLineHeight()) * 0.5f),
                                        ImGui::ColorConvertFloat4ToU32(kGold), sbTxt);
                            dl->PopClipRect();
                            dl->AddText(ImVec2(sb1.x - rightTagW + 10 * g_scale, sb0.y + (sbH - vsz.y) * 0.5f),
                                        IM_COL32(247, 218, 168, 255), vLbl);
                            ImGui::PopID();
                            ml::ui::Widgets::GradientDivider(g_scale, 4.0f);
                        }
                    }

                    // Stats table with tight label column and subtle hairline dividers (no heavy RowBg)
                    static bool     s_showTechTags  = false;
                    static uint32_t s_ccEnchItemKey = 0;
                    static int      s_ccEnchLevel   = 0;
                    if (s_ccEnchItemKey != selItem->key)
                    {
                        s_ccEnchItemKey = selItem->key;
                        s_ccEnchLevel   = 0;
                    }
                    const ItemCombatStats* cstats = !spoilHide ? ItemStats::Find(selItem->key) : nullptr;
                    const ItemEnchantLevel* selEnch = (cstats && s_ccEnchLevel > 0) ? cstats->FindEnchantLevel(s_ccEnchLevel) : nullptr;
                    if (s_ccEnchLevel > 0 && !selEnch) s_ccEnchLevel = 0;

                    ml::ui::Widgets::SectionCardBegin("item_specs_card", nullptr, nullptr, g_fontSub, g_scale);
                    const float spInnerW = std::max(80.0f * g_scale, ImGui::GetContentRegionAvail().x);

                    if (cstats && !cstats->enchantLevels.empty())
                    {
                        if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                        char enchLblBuf[48];
                        snprintf(enchLblBuf, sizeof enchLblBuf, "%s:", TR("Enhancement"));
                        const ImVec2 lblSz = ImGui::CalcTextSize(enchLblBuf);
                        const float enchR = 11.5f * g_scale;
                        const float enchDia = enchR * 2.0f;
                        const float enchGap = 5.0f * g_scale;
                        const float rowGap = 6.0f * g_scale;
                        const float spX0 = ImGui::GetCursorScreenPos().x;
                        const float startY = ImGui::GetCursorScreenPos().y;
                        const float wrapMaxX = spX0 + spInnerW;

                        dl->AddText(ImVec2(spX0, startY + (enchDia - lblSz.y) * 0.5f),
                                    ImGui::ColorConvertFloat4ToU32(kTextDim), enchLblBuf);

                        float curX = spX0 + lblSz.x + 8.0f * g_scale;
                        float curY = startY;
                        auto drawEnchNode = [&](int lvl) {
                            if (curX + enchDia > wrapMaxX && curX > spX0 + 1.0f)
                            {
                                curX = spX0;
                                curY += enchDia + rowGap;
                            }
                            const float cx = curX + enchR;
                            const float cy = curY + enchR;
                            ImGui::PushID(41000 + lvl);
                            ImGui::SetCursorScreenPos(ImVec2(curX, curY));
                            if (ImGui::InvisibleButton("##ench_node", ImVec2(enchDia, enchDia)))
                                s_ccEnchLevel = lvl;
                            const bool hov = ImGui::IsItemHovered();
                            const bool sel = (s_ccEnchLevel == lvl);
                            ml::ui::Widgets::DrawEnchantmentCircleNode(dl, ImVec2(cx, cy), enchR, sel, hov, g_scale);
                            char lbl[16];
                            snprintf(lbl, sizeof lbl, "+%d", lvl);
                            const ImVec2 tsz = ImGui::CalcTextSize(lbl);
                            dl->AddText(ImVec2(cx - tsz.x * 0.5f, cy - tsz.y * 0.5f),
                                        sel ? IM_COL32(255, 244, 214, 255) : IM_COL32(184, 176, 160, 255),
                                        lbl);
                            ImGui::PopID();
                            curX += enchDia + enchGap;
                        };
                        drawEnchNode(0);
                        for (const ItemEnchantLevel& el : cstats->enchantLevels)
                            drawEnchNode(el.level);
                        if (g_fontSmall) ImGui::PopFont();
                        ImGui::SetCursorScreenPos(ImVec2(spX0, curY + enchDia));
                        ImGui::Dummy(ImVec2(0, 4.0f * g_scale));
                    }

                    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(8.0f * g_scale, 5.5f * g_scale));
                    ImGui::PushStyleColor(ImGuiCol_TableBorderLight, ml::ui::Tokens::kHairline);
                    if (ImGui::BeginTable("##cc_r_specs", 2, ImGuiTableFlags_BordersInnerH, ImVec2(spInnerW, 0.0f)))
                    {
                        ImGui::TableSetupColumn("k", ImGuiTableColumnFlags_WidthFixed, 124.0f * g_scale);
                        ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthStretch);
                        auto rkv = [&](const char* k, const char* v, ImVec4 vc = kText) {
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%s", k);
                            ImGui::TableSetColumnIndex(1); ImGui::TextColored(vc, "%s", v);
                        };
                        rkv(TR("Category"), TR(Checklist::CategoryName(cat)), kGold);
                        rkv(TR("Subcategory"), TR(Checklist::SubCategoryName(cat, Checklist::SubCategoryOf(*selItem))));
                        if (cstats)
                        {
                            const int effAtk = cstats->EffectiveAtk(selEnch ? selEnch->level : 0);
                            const int effDef = cstats->EffectiveDef(selEnch ? selEnch->level : 0);
                            const bool showAtk = (effAtk > 0) || (selEnch && selEnch->hasAtk);
                            const bool showDef = (effDef > 0) || (selEnch && selEnch->hasDef);
                            if (showAtk)
                            {
                                char ab[32];
                                snprintf(ab, sizeof ab, "%d", effAtk);
                                const ImVec4 col = (selEnch && selEnch->hasAtk && effAtk > cstats->atk) ? kGood : kGold;
                                rkv(TR("ATK"), ab, col);
                            }
                            if (showDef)
                            {
                                char db[32];
                                snprintf(db, sizeof db, "%d", effDef);
                                const ImVec4 col = (selEnch && selEnch->hasDef && effDef > cstats->def) ? kGood : kGold;
                                rkv(TR("DEF"), db, col);
                            }
                            if (cstats->sockets > 0)
                            {
                                char sb[24];
                                snprintf(sb, sizeof sb, "%d", cstats->sockets);
                                rkv(TR("Sockets"), sb, kText);
                            }
                            if (cstats->endurance > 0)
                            {
                                char eb[24];
                                snprintf(eb, sizeof eb, "%d", cstats->endurance);
                                rkv(TR("Durability"), eb, kText);
                            }
                            if (cstats->reqLevel > 0)
                            {
                                char rb[24];
                                snprintf(rb, sizeof rb, "%d", cstats->reqLevel);
                                rkv(TR("Req. Level"), rb, kText);
                            }
                            std::string secStr;
                            auto appendSec = [&](const std::string& s) {
                                if (s.empty()) return;
                                if (!secStr.empty()) secStr += "\n";
                                secStr += s;
                            };
                            if (selEnch)
                            {
                                for (const std::string& b : selEnch->bonuses)
                                    appendSec(b);
                                for (const std::string& b : cstats->baseBonuses)
                                    if (b.compare(0, 10, "Reinforce:") == 0)
                                        appendSec(b);
                            }
                            else
                            {
                                for (const std::string& b : cstats->baseBonuses)
                                {
                                    const bool isBaseAtk = showAtk && (b.compare(0, 4, "ATK ") == 0 || b.compare(0, 4, "ATK+") == 0 || b.compare(0, 4, "ATK-") == 0);
                                    const bool isBaseDef = showDef && (b.compare(0, 4, "DEF ") == 0 || b.compare(0, 4, "DEF+") == 0 || b.compare(0, 4, "DEF-") == 0);
                                    if (!isBaseAtk && !isBaseDef)
                                        appendSec(b);
                                }
                            }
                            if (!secStr.empty())
                            {
                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%s", TR("Secondary stats"));
                                ImGui::TableSetColumnIndex(1);
                                ImGui::PushTextWrapPos(0.0f);
                                ImGui::TextColored(kText, "%s", secStr.c_str());
                                ImGui::PopTextWrapPos();
                            }
                        }
                        if (selItem->heal > 0) { char hb[32]; snprintf(hb, sizeof hb, "+%d HP", selItem->heal); rkv(TR("Effect"), hb, kGood); }
                        if (selItem->value >= 0) { char vb[48]; snprintf(vb, sizeof vb, TR("%lld copper"), selItem->value); rkv(TR("List price"), vb, kGoldDim); }
                        if (es.found > 0)
                        {
                            const time_t t = static_cast<time_t>(es.found);
                            struct tm lt{};
                            if (localtime_s(&lt, &t) == 0) { char tb[32]; strftime(tb, sizeof tb, "%d/%m/%Y %H:%M", &lt); rkv(TR("First found"), tb, kGood); }
                        }
                        if (!selItem->tags.empty() && !spoilHide && s_showTechTags)
                        {
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%s", TR("Attributes"));
                            ImGui::TableSetColumnIndex(1);
                            ImGui::PushTextWrapPos(0.0f);
                            const std::string friendlyTags = FormatFriendlyTags(selItem->tags);
                            ImGui::TextColored(kTextDim, "%s", friendlyTags.c_str());
                            ImGui::PopTextWrapPos();
                        }
                        ImGui::EndTable();
                    }
                    ImGui::PopStyleColor();
                    ImGui::PopStyleVar();
                    ml::ui::Widgets::SectionCardEnd(g_scale, spoilHide ? cardHairlineHi : TierColor(selItem->tier));

                    // Balanced horizontal action bar (tags, goal, compare, collection toggle)
                    ImGui::Dummy(ImVec2(0, 10.0f * g_scale));
                    {
                        const float barMaxX = contentX0 + cardW;
                        auto sameLineIfFits = [&](const char* lbl, float padX) {
                            const float bw = ImGui::CalcTextSize(lbl).x + padX * 2.0f * g_scale;
                            if (ImGui::GetItemRectMax().x + bw + ImGui::GetStyle().ItemSpacing.x <= barMaxX)
                                ImGui::SameLine();
                        };
                        bool anyBefore = false;
                        if (!spoilHide)
                        {
                            if (!selItem->tags.empty())
                            {
                                const char* tLbl = s_showTechTags ? TR("Hide tags") : TR("Show tags");
                                if (PrettyButton(tLbl, s_showTechTags, nullptr, 9.0f, 3.5f, 4.0f))
                                    s_showTechTags = !s_showTechTags;
                                anyBefore = true;
                            }
                            const bool wishOn = IsWishlisted(selItem->key);
                            const char* wLbl = wishOn ? TR("Pinned in goals") : TR("Pin goal");
                            if (anyBefore) sameLineIfFits(wLbl, 9.0f);
                            const ImVec4 wCol(0.46f, 0.22f, 0.08f, 0.96f);
                            if (PrettyButton(wLbl, wishOn, wishOn ? &wCol : nullptr, 9.0f, 3.5f, 4.0f))
                                ToggleWishlist(selItem->key);
                            anyBefore = true;

                            const bool isCmpSelf = (s_compareKey == selItem->key);
                            const char* cLbl = isCmpSelf ? TR("Comparing (Base)") : TR("Compare");
                            sameLineIfFits(cLbl, 9.0f);
                            if (PrettyButton(cLbl, isCmpSelf, nullptr, 9.0f, 3.5f, 4.0f))
                                s_compareKey = isCmpSelf ? 0 : selItem->key;
                        }
                        const char* btnLbl = owned ? TR("Remove / Toggle") : TR("Add to my collection");
                        if (anyBefore) sameLineIfFits(btnLbl, 10.0f);
                        const ImVec4 tgFill = owned ? ImVec4(0.46f, 0.06f, 0.08f, 1.0f) : ImVec4(0.18f, 0.44f, 0.25f, 1.0f);
                        if (PrettyButton(btnLbl, true, &tgFill, 10.0f, 3.5f, 4.0f))
                            Checklist::CycleManual(selItem->key);
                    }

                    if (cstats)
                    {
                        const std::vector<std::string>& skills = ItemStats::ActiveSkills(*cstats);
                        if (!skills.empty())
                        {
                            ImGui::Dummy(ImVec2(0, 10.0f * g_scale));
                            if (g_fontSub) ImGui::PushFont(g_fontSub);
                            ImGui::TextColored(kGold, "%s", TR("Skills / Passives / Effects"));
                            if (g_fontSub) ImGui::PopFont();
                            ml::ui::Widgets::GradientDivider(g_scale, 3.0f);

                            for (const std::string& sk : skills)
                            {
                                const ImVec2 sk0 = ImGui::GetCursorScreenPos();
                                const float skPadX = 14.0f * g_scale;
                                const float skPadY = 12.0f * g_scale;
                                const float skWrapW = std::max(80.0f * g_scale, cardW - skPadX * 2.0f);
                                dl->ChannelsSplit(2);
                                dl->ChannelsSetCurrent(1);
                                ImGui::Dummy(ImVec2(0, skPadY));
                                ImGui::SetCursorScreenPos(ImVec2(sk0.x + skPadX, ImGui::GetCursorScreenPos().y));
                                ImGui::BeginGroup();
                                const size_t colon = sk.find(": ");
                                if (colon != std::string::npos && colon > 0 && colon <= 26)
                                {
                                    const std::string head = sk.substr(0, colon);
                                    const char* tail = sk.c_str() + colon + 2;
                                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + skWrapW);
                                    if (g_fontSub) ImGui::PushFont(g_fontSub);
                                    ImGui::TextColored(kGold, "\xE2\x97\x86  %s", head.c_str());
                                    if (g_fontSub) ImGui::PopFont();
                                    ImGui::Dummy(ImVec2(0, 2.0f * g_scale));
                                    ImGui::TextColored(kText, "%s", tail);
                                    ImGui::PopTextWrapPos();
                                }
                                else
                                {
                                    ImGui::TextColored(kGold, "\xE2\x97\x86");
                                    ImGui::SameLine(0.0f, 7.0f * g_scale);
                                    ImGui::BeginGroup();
                                    const float remW = std::max(60.0f * g_scale, (sk0.x + skPadX + skWrapW) - ImGui::GetCursorScreenPos().x);
                                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + remW);
                                    ImGui::TextColored(kText, "%s", sk.c_str());
                                    ImGui::PopTextWrapPos();
                                    ImGui::EndGroup();
                                }
                                ImGui::EndGroup();
                                ImGui::Dummy(ImVec2(0, skPadY));
                                const ImVec2 sk1(sk0.x + cardW, ImGui::GetCursorScreenPos().y);
                                dl->ChannelsSetCurrent(0);
                                const ImU32 skAccent = ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kGoldDim);
                                ml::ui::Widgets::DrawTexturedSectionCard(dl, sk0, sk1, skAccent, g_scale);
                                dl->AddRectFilled(ImVec2(sk0.x + 2.0f * g_scale, sk0.y + 12.0f * g_scale),
                                                  ImVec2(sk0.x + 4.2f * g_scale, sk1.y - 12.0f * g_scale), skAccent, 1.0f);
                                dl->ChannelsMerge();
                                ImGui::SetCursorScreenPos(ImVec2(sk0.x, sk1.y + 10.0f * g_scale));
                            }
                        }
                    }

                    // Side-by-Side Comparison Panel (#4) when comparing two distinct items
                    if (!spoilHide && s_compareKey != 0 && s_compareKey != selItem->key)
                    {
                        if (const Item* cmpItem = ItemDb::Find(s_compareKey))
                        {
                            ImGui::Dummy(ImVec2(0, 10.0f * g_scale));
                            ml::ui::Widgets::SectionCardBegin("cmp_panel", TR("Side-by-Side Comparison"),
                                                              TR("Shift+Click any item to update comparison."), g_fontSub, g_scale);
                            if (ImGui::BeginTable("##cmp_tbl", 3, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg))
                            {
                                ImGui::TableSetupColumn("metric", ImGuiTableColumnFlags_WidthFixed, 110.0f * g_scale);
                                ImGui::TableSetupColumn("base",   ImGuiTableColumnFlags_WidthStretch);
                                ImGui::TableSetupColumn("cur",    ImGuiTableColumnFlags_WidthStretch);
                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%s", TR("Item"));
                                ImGui::TableSetColumnIndex(1); ImGui::TextColored(kGoldDim, "%s", ItemDisplayName(cmpItem));
                                ImGui::TableSetColumnIndex(2); ImGui::TextColored(kGold,    "%s", dispName);

                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%s", TR("Tier"));
                                ImGui::TableSetColumnIndex(1); ImGui::Text("T%d", cmpItem->tier);
                                ImGui::TableSetColumnIndex(2);
                                {
                                    const int dTier = selItem->tier - cmpItem->tier;
                                    if (dTier != 0) ImGui::TextColored(dTier > 0 ? kGood : kDanger, "T%d (%+d)", selItem->tier, dTier);
                                    else            ImGui::Text("T%d (=)", selItem->tier);
                                }

                                const ItemCombatStats* cmpStats = ItemStats::Find(cmpItem->key);
                                const ItemCombatStats* curStats = cstats;
                                if (cmpStats || curStats)
                                {
                                    const int baseAtk = cmpStats ? cmpStats->atk : 0;
                                    const int curAtk  = curStats ? curStats->EffectiveAtk(selEnch ? selEnch->level : 0) : 0;
                                    if ((cmpStats && cmpStats->atk > 0) || (curStats && (curAtk > 0 || (selEnch && selEnch->hasAtk))))
                                    {
                                        ImGui::TableNextRow();
                                        ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%s", TR("ATK"));
                                        ImGui::TableSetColumnIndex(1); ImGui::Text("%d", baseAtk);
                                        ImGui::TableSetColumnIndex(2);
                                        {
                                            const int dAtk = curAtk - baseAtk;
                                            if (dAtk != 0) ImGui::TextColored(dAtk > 0 ? kGood : kDanger, "%d (%+d)", curAtk, dAtk);
                                            else           ImGui::Text("%d (=)", curAtk);
                                        }
                                    }

                                    const int baseDef = cmpStats ? cmpStats->def : 0;
                                    const int curDef  = curStats ? curStats->EffectiveDef(selEnch ? selEnch->level : 0) : 0;
                                    if ((cmpStats && cmpStats->def > 0) || (curStats && (curDef > 0 || (selEnch && selEnch->hasDef))))
                                    {
                                        ImGui::TableNextRow();
                                        ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%s", TR("DEF"));
                                        ImGui::TableSetColumnIndex(1); ImGui::Text("%d", baseDef);
                                        ImGui::TableSetColumnIndex(2);
                                        {
                                            const int dDef = curDef - baseDef;
                                            if (dDef != 0) ImGui::TextColored(dDef > 0 ? kGood : kDanger, "%d (%+d)", curDef, dDef);
                                            else           ImGui::Text("%d (=)", curDef);
                                        }
                                    }

                                    const int baseSock = cmpStats ? cmpStats->sockets : 0;
                                    const int curSock  = curStats ? curStats->sockets : 0;
                                    if (baseSock > 0 || curSock > 0)
                                    {
                                        ImGui::TableNextRow();
                                        ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%s", TR("Sockets"));
                                        ImGui::TableSetColumnIndex(1); ImGui::Text("%d", baseSock);
                                        ImGui::TableSetColumnIndex(2);
                                        {
                                            const int dSock = curSock - baseSock;
                                            if (dSock != 0) ImGui::TextColored(dSock > 0 ? kGood : kDanger, "%d (%+d)", curSock, dSock);
                                            else            ImGui::Text("%d (=)", curSock);
                                        }
                                    }
                                }

                                if (cmpItem->heal > 0 || selItem->heal > 0)
                                {
                                    ImGui::TableNextRow();
                                    ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%s", TR("Effect"));
                                    ImGui::TableSetColumnIndex(1); ImGui::Text("+%d HP", cmpItem->heal);
                                    ImGui::TableSetColumnIndex(2);
                                    {
                                        const int dHeal = selItem->heal - cmpItem->heal;
                                        if (dHeal != 0) ImGui::TextColored(dHeal > 0 ? kGood : kDanger, "+%d HP (%+d)", selItem->heal, dHeal);
                                        else            ImGui::Text("+%d HP", selItem->heal);
                                    }
                                }

                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%s", TR("List price"));
                                ImGui::TableSetColumnIndex(1);
                                if (cmpItem->value >= 0) ImGui::Text("%lld", cmpItem->value); else ImGui::TextDisabled("-");
                                ImGui::TableSetColumnIndex(2);
                                if (selItem->value >= 0 && cmpItem->value >= 0)
                                {
                                    const long long dVal = selItem->value - cmpItem->value;
                                    if (dVal != 0) ImGui::TextColored(dVal > 0 ? kGood : kDanger, "%lld (%+lld)", selItem->value, dVal);
                                    else           ImGui::Text("%lld (=)", selItem->value);
                                }
                                else if (selItem->value >= 0) ImGui::Text("%lld", selItem->value);
                                else ImGui::TextDisabled("-");

                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%s", TR("Status"));
                                ImGui::TableSetColumnIndex(1);
                                {
                                    const bool co = Checklist::IsOwned(cmpItem->key);
                                    ImGui::TextColored(co ? kGood : kWarn, "%s", TR(co ? "Owned" : "Missing"));
                                }
                                ImGui::TableSetColumnIndex(2);
                                ImGui::TextColored(owned ? kGood : kWarn, "%s", TR(owned ? "Owned" : "Missing"));

                                const Checklist::ItemSetEntry* sA = FindSetForItem(cmpItem->key);
                                const Checklist::ItemSetEntry* sB = FindSetForItem(selItem->key);
                                if (sA || sB)
                                {
                                    ImGui::TableNextRow();
                                    ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%s", TR("Sets"));
                                    ImGui::TableSetColumnIndex(1); ImGui::TextWrapped("%s", sA ? SetDisplayName(*sA).c_str() : "-");
                                    ImGui::TableSetColumnIndex(2); ImGui::TextWrapped("%s", sB ? SetDisplayName(*sB).c_str() : "-");
                                }
                                ImGui::EndTable();
                            }
                            if (PrettyButton(TR("Swap items"), false, nullptr, 10.0f, 3.0f, 3.0f))
                            {
                                const uint32_t oldCur = selItem->key;
                                s_ccSelKey = s_compareKey;
                                s_compareKey = oldCur;
                            }
                            ImGui::SameLine();
                            if (PrettyButton(TR("Clear comparison"), false, nullptr, 10.0f, 3.0f, 3.0f))
                                s_compareKey = 0;
                            ml::ui::Widgets::SectionCardEnd(g_scale);
                        }
                    }

                    ImGui::Dummy(ImVec2(0, 10.0f * g_scale));
                    CollectionSection(TR("Where to get it"));
                    const bool hasRealLoc = (nearHit != nullptr || hasStaticCoord);
                    const bool hiddenBySpoilers = (spoilHide && !nearHit && rawHasStaticCoord);
                    const float px = nearHit ? nearHit->x : (hasStaticCoord ? staticCoord.x : 0.0f);
                    const float py = nearHit ? nearHit->y : (hasStaticCoord ? staticCoord.y : 0.0f);
                    const float pz = nearHit ? nearHit->z : (hasStaticCoord ? staticCoord.z : 0.0f);
                    const char* staticLocTitle = TR("Catalog location");
                    if (hasStaticCoord)
                    {
                        if (staticCoord.source == "Loja") staticLocTitle = TR("Shop location from catalog");
                        else if (staticCoord.source == "Bau") staticLocTitle = TR("Chest location from catalog");
                        else if (staticCoord.source == "Expedicao") staticLocTitle = TR("Expedition location from catalog");
                        else if (staticCoord.source == "Pesquisa") staticLocTitle = TR("Research location from catalog");
                        else if (staticCoord.source == "Ferreiro") staticLocTitle = TR("Blacksmith / crafting location");
                        else if (staticCoord.source == "Recuperar") staticLocTitle = TR("Recovery NPC (after obtaining/losing)");
                    }
                    const char* cardLocTitle = nearHit ? TR("Detected nearby in the world")
                                                       : (hasStaticCoord ? staticLocTitle : nullptr);
                    const char* cardLocSub   = nearHit ? TranslateNearbyVerdict(nearHit->verdict)
                                                       : (hasStaticCoord ? TranslateCoordSource(staticCoord.source) : nullptr);
                    renderCoordPinActions(selItem->key, dispName, selItem->klass.c_str(),
                                          hasRealLoc, hiddenBySpoilers, px, py, pz,
                                          cardLocTitle, cardLocSub, (nearHit != nullptr));
                    if (hasStaticCoord && !nearHit && !spoilHide)
                    {
                        ImGui::PushTextWrapPos(0.0f);
                        ImGui::TextDisabled("%s: X %.0f, Z %.0f  \xC2\xB7  %s", TR("Map coordinates"), staticCoord.x, staticCoord.z,
                                            TR("Region not included in catalog"));
                        ImGui::PopTextWrapPos();
                        if (PrettyButton(TR("Report wrong location"), false, nullptr, 10.0f, 3.0f, 4.0f))
                        {
                            char report[512];
                            snprintf(report, sizeof report, "Master Looter location report\nItem: %s (key %u)\nSource: %s\nCoordinates: X %.1f, Y %.1f, Z %.1f\nRegion: unknown",
                                     dispName, selItem->key, TranslateCoordSource(staticCoord.source), staticCoord.x, staticCoord.y, staticCoord.z);
                            ImGui::SetClipboardText(report);
                            State::Get().Notify(TR("Location report copied to clipboard."), 2400);
                        }
                    }
                    if ((nearHit || hasStaticCoord) && ls.hasPos)
                    {
                        ImGui::PushTextWrapPos(0.0f);
                        ImGui::TextDisabled("%s", TR("The in-game map calculates the route distance after you mark the destination."));
                        ImGui::PopTextWrapPos();
                    }

                    // Obtainment sections strictly ordered:
                    //   1) Direct how-to-obtain ("Como obter")
                    //   2) Crafting / Blueprints ("Onde craftar / FabricaÃ§Ã£o") if any
                    //   3) Recover ("Onde recuperar") if any
                    const std::string& rawSrc = Checklist::SourcesOf(selItem->key);
                    if (!rawSrc.empty() && !spoilHide)
                    {
                        struct ParsedSrc { std::string lbl; std::string body; ImVec4 col; int group; };
                        std::vector<ParsedSrc> directGrp, craftGrp, recoverGrp;
                        size_t pos = 0;
                        while (pos < rawSrc.size())
                        {
                            size_t bar = rawSrc.find('|', pos);
                            if (bar == std::string::npos) bar = rawSrc.size();
                            const std::string seg = rawSrc.substr(pos, bar - pos);
                            pos = (bar < rawSrc.size()) ? (bar + 1) : bar;

                            const char* label = nullptr;
                            const char* body  = seg.c_str();
                            ImVec4 badgeCol = kGold;
                            int group = 0; // 0 = direct obtain, 1 = craft, 2 = recover
                            struct SrcPrefix { const char* pfx; const char* lbl; ImVec4 col; int grp; };
                            static const SrcPrefix kSrcPrefixes[] = {
                                { "Receita ensina: ",        "Recipe teaches",     ImVec4(0.95f, 0.80f, 0.35f, 1.0f), 0 },
                                { "Projeto do site: ",       "Blueprint required (crimsondesert.gg)", ImVec4(0.55f, 0.88f, 0.72f, 1.0f), 1 },
                                { "Projeto: ",              "Blueprint",          ImVec4(0.55f, 0.88f, 0.72f, 1.0f), 1 },
                                { "Fabricar: ",             "Crafting",           ImVec4(0.42f, 0.85f, 0.48f, 1.0f), 1 },
                                { "Loja: ",                 "Shop / Vendor",      ImVec4(0.55f, 0.85f, 0.95f, 1.0f), 0 },
                                { "Missao: ",               "Quest",              ImVec4(0.95f, 0.80f, 0.35f, 1.0f), 0 },
                                { "Bau/Caixa: ",            "Chest / Box",        ImVec4(0.95f, 0.78f, 0.35f, 1.0f), 0 },
                                { "Dropa de: ",             "Enemy Drops",        ImVec4(0.95f, 0.56f, 0.38f, 1.0f), 0 },
                                { "Furtar: ",               "Steal",              ImVec4(0.86f, 0.65f, 0.92f, 1.0f), 0 },
                                { "Esfolar: ",              "Skinning",           ImVec4(0.86f, 0.65f, 0.92f, 1.0f), 0 },
                                { "Coletar: ",              "Gather",             ImVec4(0.45f, 0.84f, 0.55f, 1.0f), 0 },
                                { "Capturar: ",             "Capture",            ImVec4(0.45f, 0.84f, 0.55f, 1.0f), 0 },
                                { "Captura/Pesca: ",        "Fishing / Capture",  ImVec4(0.45f, 0.82f, 0.92f, 1.0f), 0 },
                                { "Objeto no mundo: ",      "World object",       ImVec4(0.95f, 0.78f, 0.35f, 1.0f), 0 },
                                { "Local no mapa: ",        "Map location",       ImVec4(0.90f, 0.72f, 0.30f, 1.0f), 0 },
                                { "Chao do mundo: ",        "World drop",         ImVec4(0.90f, 0.72f, 0.30f, 1.0f), 0 },
                                { "Expedicao: ",            "Expedition",         ImVec4(0.68f, 0.78f, 0.95f, 1.0f), 0 },
                                { "Pesquisa: ",             "Research",           ImVec4(0.68f, 0.78f, 0.95f, 1.0f), 0 },
                                { "Confianca: ",            "Trust (NPC)",        ImVec4(0.95f, 0.72f, 0.82f, 1.0f), 0 },
                                { "Recuperar apos perder: ", "Recover",           ImVec4(0.92f, 0.56f, 0.48f, 1.0f), 2 },
                                { "Equipamento inicial: ",  "Starting gear",      ImVec4(0.75f, 0.75f, 0.82f, 1.0f), 0 },
                                { "Coleta no mundo: ",      "World gather",       ImVec4(0.42f, 0.85f, 0.48f, 1.0f), 0 },
                                { "Threat: ",               "Threat (Target)",    ImVec4(0.95f, 0.56f, 0.38f, 1.0f), 0 },
                                { "Gift: ",                 "Gift / Reward",      ImVec4(0.95f, 0.80f, 0.35f, 1.0f), 0 },
                                { "MiniGame_Success: ",     "Minigame",           ImVec4(0.68f, 0.78f, 0.95f, 1.0f), 0 },
                                { "Help: ",                 "Help / Event",       ImVec4(0.55f, 0.85f, 0.95f, 1.0f), 0 },
                                { "Putpocket: ",            "Pickpocket / Trade", ImVec4(0.86f, 0.65f, 0.92f, 1.0f), 0 },
                                { "Craft: ",                nullptr,              ImVec4(0.42f, 0.85f, 0.48f, 1.0f), 1 },
                                { "Equip/Drop: ",           nullptr,              ImVec4(0.90f, 0.72f, 0.30f, 1.0f), 0 },
                                { "Drop: ",                 nullptr,              ImVec4(0.95f, 0.56f, 0.38f, 1.0f), 0 },
                                { "Chest/Obj: ",            nullptr,              ImVec4(0.95f, 0.78f, 0.35f, 1.0f), 0 },
                                { "Shop/Obj: ",             nullptr,              ImVec4(0.55f, 0.85f, 0.95f, 1.0f), 0 },
                                { "Gather: ",               nullptr,              ImVec4(0.42f, 0.85f, 0.48f, 1.0f), 0 },
                            };
                            const bool isPtBr = IsPtLang();
                            std::string bodyStr;
                            for (const SrcPrefix& sp : kSrcPrefixes)
                            {
                                const size_t plen = strlen(sp.pfx);
                                if (seg.compare(0, plen, sp.pfx) == 0)
                                {
                                    body += plen;
                                    badgeCol = sp.col;
                                    group = sp.grp;
                                    if (strcmp(sp.pfx, "Missao: ") == 0)
                                    {
                                        bodyStr = LocPack::TranslateQuestList(body);
                                        if (bodyStr == body && isPtBr)
                                            bodyStr = Checklist::TranslateQuestListPtBr(body);
                                        body = bodyStr.c_str();
                                    }
                                    else if (strcmp(sp.pfx, "Dropa de: ") == 0 || strcmp(sp.pfx, "Furtar: ") == 0 || strcmp(sp.pfx, "Esfolar: ") == 0)
                                    {
                                        bodyStr = LocPack::TranslateEnemyList(body);
                                        body = bodyStr.c_str();
                                    }
                                    if (sp.lbl) label = TR(sp.lbl);
                                    else if (strcmp(sp.pfx, "Craft: ") == 0) label = TR("Crafting");
                                    else if (strcmp(sp.pfx, "Equip/Drop: ") == 0) label = TR("Worn / Drop");
                                    else if (strcmp(sp.pfx, "Drop: ") == 0) label = TR("Drop source");
                                    else if (strcmp(sp.pfx, "Chest/Obj: ") == 0) label = TR("Chest / Object");
                                    else if (strcmp(sp.pfx, "Shop/Obj: ") == 0) label = TR("Shop / Object");
                                    else label = TR("Gather node");
                                    break;
                                }
                            }
                            if (!label)
                            {
                                const size_t colon = seg.find(": ");
                                if (colon != std::string::npos && colon < 28)
                                {
                                    static thread_local std::string s_dynLbl;
                                    s_dynLbl = seg.substr(0, colon);
                                    label = s_dynLbl.c_str();
                                    body = seg.c_str() + colon + 2;
                                }
                                else
                                {
                                    label = TR("How to obtain");
                                }
                            }
                            ParsedSrc ps{ label, body, badgeCol, group };
                            if (group == 1) craftGrp.push_back(std::move(ps));
                            else if (group == 2) recoverGrp.push_back(std::move(ps));
                            else directGrp.push_back(std::move(ps));
                        }
                        if (!directGrp.empty())
                        {
                            ImGui::Dummy(ImVec2(0, 10 * g_scale));
                            if (g_fontSub) ImGui::PushFont(g_fontSub);
                            ImGui::TextColored(kGold, "%s", TR("How to obtain (Direct)"));
                            if (g_fontSub) ImGui::PopFont();
                            ml::ui::Widgets::GradientDivider(g_scale, 2.0f);
                            for (const auto& ps : directGrp)
                            {
                                drawHighContrastCard(ps.lbl.c_str(), ps.col, ps.body.c_str(), kText);
                                const bool enemySource = ps.lbl == TR("Enemy Drops") ||
                                                         ps.lbl == TR("Steal") || ps.lbl == TR("Skinning");
                                if (!enemySource) continue;
                                const auto enemies = ParseBestiaryEnemyNames(ps.body.c_str());
                                if (enemies.empty()) continue;
                                ImGui::TextDisabled("%s", TR("Open an enemy in the Drop Bestiary:"));
                                ImGui::PushID(static_cast<int>(selItem->key));
                                ImGui::PushID(ps.lbl.c_str());
                                for (const auto& enemy : enemies)
                                {
                                    std::string button = enemy.first;
                                    if (!enemy.second.empty()) button += " (" + enemy.second + ")";
                                    ImGui::PushID(enemy.first.c_str());
                                    if (ImGui::Button(button.c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 0)))
                                    {
                                        s_bestJumpEnemy = enemy.first;
                                        s_ccNav = CcNavMode::Bestiary;
                                        s_ccSelSetKey.clear();
                                    }
                                    ImGui::PopID();
                                }
                                ImGui::PopID();
                                ImGui::PopID();
                            }
                        }
                        if (!craftGrp.empty())
                        {
                            ImGui::Dummy(ImVec2(0, 10 * g_scale));
                            if (g_fontSub) ImGui::PushFont(g_fontSub);
                            ImGui::TextColored(kGood, "%s", TR("Crafting / Blueprints"));
                            if (g_fontSub) ImGui::PopFont();
                            ml::ui::Widgets::GradientDivider(g_scale, 2.0f);

                            // ---- Crafting Tree (recursive) + Auto-GPS route -------------------------
                            if (selItem)
                            {
                                ml::ui::Widgets::SectionCardBegin("craft_tree_card", nullptr, nullptr, g_fontSub, g_scale);
                                ImGuiWindow* treeWin = ImGui::GetCurrentWindow();
                                const float savedWinPadX = treeWin->WindowPadding.x;
                                treeWin->WindowPadding.x = 0.0f;
                                const bool treeOpen = ImGui::CollapsingHeader(TR("Crafting Tree"));
                                treeWin->WindowPadding.x = savedWinPadX;
                                if (treeOpen)
                                {
                                    static uint32_t s_treeKey = 0;
                                    static uint64_t s_treeVer = ~0ull;
                                    static CraftGraph::Result s_tree;
                                    const uint64_t treeVer = Checklist::Version();
                                    if (s_treeKey != selItem->key || s_treeVer != treeVer)
                                    {
                                        s_tree = CraftGraph::BuildLive(selItem->key, 1);
                                        s_treeKey = selItem->key;
                                        s_treeVer = treeVer;
                                    }
                                    std::function<void(const CraftGraph::Node&, int)> drawNode;
                                    drawNode = [&](const CraftGraph::Node& nd, int depth) {
                                        const std::string nm = !nd.name.empty() ? nd.name
                                            : (!nd.tagSpec.empty() ? nd.tagSpec : std::string("?"));
                                        ImGui::PushID(&nd);
                                        ImGui::Indent(depth > 0 ? 12.0f * g_scale : 0.0f);
                                        if (nd.crafted)
                                        {
                                            ImGui::TextColored(kGood, "%s x%lld", nm.c_str(), nd.need);
                                            if (!nd.station.empty())
                                            {
                                                ImGui::SameLine(0.0f, 8.0f * g_scale);
                                                ImGui::TextColored(kTextDim, "(%s)", nd.station.c_str());
                                            }
                                            for (const CraftGraph::Node& ch : nd.children) drawNode(ch, depth + 1);
                                        }
                                        else
                                        {
                                            const long long miss = nd.need - nd.fromStock;
                                            ImGui::TextColored(miss > 0 ? kWarn : kGood, "%s  %lld/%lld", nm.c_str(),
                                                               nd.fromStock, nd.need);
                                            if (nd.cycleCut)
                                            {
                                                ImGui::SameLine(0.0f, 8.0f * g_scale);
                                                ImGui::TextColored(kTextDim, "(%s)", TR("cycle"));
                                            }
                                        }
                                        ImGui::Unindent(depth > 0 ? 12.0f * g_scale : 0.0f);
                                        ImGui::PopID();
                                    };
                                    if (!s_tree.hasRecipe)
                                        ImGui::TextColored(kTextDim, "%s", TR("No recipe"));
                                    else
                                    {
                                        ImGui::PushTextWrapPos(0.0f);
                                        drawNode(s_tree.root, 0);
                                        ImGui::Dummy(ImVec2(0, 3 * g_scale));
                                        ImGui::TextColored(kGold, "%s", TR("Missing raw materials"));
                                        if (s_tree.raw.empty())
                                            ImGui::TextColored(kGood, "%s", TR("Everything needed is in the bag"));
                                        for (const CraftGraph::RawNeed& rn : s_tree.raw)
                                        {
                                            const std::string rnm = !rn.name.empty() ? rn.name
                                                : (!rn.tagSpec.empty() ? rn.tagSpec : std::string("?"));
                                            ImGui::TextColored(kWarn, "  %s  x%lld", rnm.c_str(), rn.missing);
                                        }
                                        ImGui::PopTextWrapPos();
                                    }

                                    const bool routeOn = CraftRoute::Active() && CraftRoute::ProductKey() == selItem->key;
                                    if (routeOn)
                                    {
                                        const CraftRoute::Status rs = CraftRoute::GetStatus();
                                        if (rs.hasTarget)
                                            ImGui::TextColored(kGood, "%s: %s", TR("Heading to"), rs.targetLabel.c_str());
                                        else if (rs.noLocation)
                                            ImGui::TextColored(kWarn, "%s", TR("No known location for the missing materials"));
                                        if (ImGui::Button(TR("Stop Route"), ImVec2(0, 28.0f * g_scale)))
                                        {
                                            CraftRoute::Stop();
                                            events::ClearWorldMapDestination();
                                        }
                                    }
                                    else if (s_tree.hasRecipe)
                                    {
                                        if (ImGui::Button(TR("Track Route (Auto-GPS)"), ImVec2(0, 28.0f * g_scale)))
                                            CraftRoute::Start(selItem->key, 1);
                                    }
                                    ImGui::Dummy(ImVec2(0, 4 * g_scale));
                                }
                                ml::ui::Widgets::SectionCardEnd(g_scale, IM_COL32(107, 217, 122, 255));
                            }

                            const long long sellVal = (selItem && selItem->value > 0) ? selItem->value : 0;
                            for (size_t gi = 0; gi < craftGrp.size(); ++gi)
                            {
                                const auto& ps = craftGrp[gi];
                                const std::vector<ParsedRecipe> prs = ParseRecipesString(ps.body);
                                int bh = 0, bt = 0;
                                const bool isRdy = BestRecipeReadiness(prs, &bh, &bt);
                                Recipes::Evaluation ev{};
                                const bool hasEcon = Recipes::EvaluateParsedLive(prs, sellVal, &ev);
                                const long long profit = ev.profitPerUnit;
                                const int batch = ev.craftable;

                                char cardId[32];
                                snprintf(cardId, sizeof cardId, "craft_grp_%zu", gi);
                                ml::ui::Widgets::SectionCardBegin(cardId, nullptr, nullptr, g_fontSub, g_scale);
                                const float cfInnerW = std::max(80.0f * g_scale, ImGui::GetContentRegionAvail().x);
                                const float cfMaxX = contentX0 + cardW - 14.0f * g_scale;

                                // Compact subheader + readiness status without repeating dense recipe text
                                if (g_fontSub) ImGui::PushFont(g_fontSub);
                                ImGui::TextColored(ps.col, "%s", ps.lbl.c_str());
                                if (g_fontSub) ImGui::PopFont();
                                if (bt > 0)
                                {
                                    ImGui::SameLine(0.0f, 10.0f * g_scale);
                                    if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                                    if (isRdy)
                                        ImGui::TextColored(kGood, "%s x%d  (%d/%d %s)", TR("READY"), std::max(1, batch), bh, bt, TR("mat."));
                                    else
                                        ImGui::TextColored(kWarn, "%s: %d/%d %s", TR("Crafting"), bh, bt, TR("mat."));
                                    if (g_fontSmall) ImGui::PopFont();
                                }

                                if (hasEcon)
                                {
                                    long long matCost = 0;
                                    if (!prs.empty())
                                    {
                                        for (const RecipeIngredient& ri : prs[0].ings)
                                        {
                                            if (ri.key)
                                            {
                                                if (const Item* ii = ItemDb::Find(ri.key))
                                                    if (ii->value > 0) matCost += ii->value * ri.need;
                                            }
                                        }
                                    }
                                    if (sellVal > 0 || matCost > 0 || profit != 0)
                                    {
                                        char sellTxt[48], costTxt[48], profTxt[64];
                                        FormatReadableCopper(sellVal, sellTxt, sizeof sellTxt, false, false);
                                        FormatReadableCopper(matCost, costTxt, sizeof costTxt, false, false);
                                        FormatReadableCopper(profit, profTxt, sizeof profTxt, true, true);
                                        if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                                        if (cfInnerW >= 360.0f * g_scale)
                                        {
                                            ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(6.0f * g_scale, 3.0f * g_scale));
                                            ImGui::PushStyleColor(ImGuiCol_TableBorderLight, ml::ui::Tokens::kHairline);
                                            char econTblId[32];
                                            snprintf(econTblId, sizeof econTblId, "##craft_econ_%zu", gi);
                                            if (ImGui::BeginTable(econTblId, 3, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp, ImVec2(cfInnerW, 0.0f)))
                                            {
                                                ImGui::TableSetupColumn("sell", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                                                ImGui::TableSetupColumn("mat",  ImGuiTableColumnFlags_WidthStretch, 1.0f);
                                                ImGui::TableSetupColumn("prof", ImGuiTableColumnFlags_WidthStretch, 1.45f);
                                                ImGui::TableNextRow();
                                                ImGui::TableSetColumnIndex(0);
                                                ImGui::PushTextWrapPos(0.0f);
                                                ImGui::TextDisabled("%s: %s", TR("List price"), sellTxt);
                                                ImGui::PopTextWrapPos();
                                                ImGui::TableSetColumnIndex(1);
                                                ImGui::PushTextWrapPos(0.0f);
                                                ImGui::TextDisabled("%s: %s", TR("Materials"), costTxt);
                                                ImGui::PopTextWrapPos();
                                                ImGui::TableSetColumnIndex(2);
                                                ImGui::PushTextWrapPos(0.0f);
                                                ImGui::TextColored(profit > 0 ? kGood : (profit < 0 ? kWarn : kMuted),
                                                                   "%s \xC2\xB7 %s x%d", profTxt, TR("Can craft now:"), batch);
                                                ImGui::PopTextWrapPos();
                                                ImGui::EndTable();
                                            }
                                            ImGui::PopStyleColor();
                                            ImGui::PopStyleVar();
                                        }
                                        else
                                        {
                                            // Compact 2-line layout for narrow detail panels
                                            ImGui::PushTextWrapPos(0.0f);
                                            ImGui::TextDisabled("%s: %s  \xC2\xB7  %s: %s",
                                                                TR("List price"), sellTxt, TR("Materials"), costTxt);
                                            ImGui::TextColored(profit > 0 ? kGood : (profit < 0 ? kWarn : kMuted),
                                                               "%s \xC2\xB7 %s x%d", profTxt, TR("Can craft now:"), batch);
                                            ImGui::PopTextWrapPos();
                                        }
                                        if (g_fontSmall) ImGui::PopFont();
                                    }
                                }

                                if (prs.empty())
                                {
                                    const std::string dispBody = TranslateRecipeDisplay(ps.body);
                                    ImGui::PushTextWrapPos(0.0f);
                                    ImGui::TextColored(kText, "%s", dispBody.c_str());
                                    ImGui::PopTextWrapPos();
                                }
                                else
                                {
                                    for (size_t rpi = 0; rpi < prs.size(); ++rpi)
                                    {
                                        if (prs[rpi].ings.empty()) continue;
                                        for (size_t ii = 0; ii < prs[rpi].ings.size(); ++ii)
                                        {
                                            const RecipeIngredient& ri = prs[rpi].ings[ii];
                                            char uidBuf[40];
                                            snprintf(uidBuf, sizeof uidBuf, "ing_%zu_%zu_%zu", gi, rpi, ii);
                                            if (DrawIngredientChip(uidBuf, ri.name, ri.key, ri.tagSpec, ri.need,
                                                                   ii > 0, cfMaxX, 10.0f, 3.5f, 9.0f) && ri.key)
                                            {
                                                s_ccSelKey = ri.key;
                                                s_ccSelSetKey.clear();
                                                s_ccDetailScroll = true;
                                            }
                                        }
                                        ImGui::Dummy(ImVec2(0, 3 * g_scale));
                                    }
                                }

                                ml::ui::Widgets::SectionCardEnd(g_scale, ImGui::ColorConvertFloat4ToU32(ps.col));
                            }
                        }
                        if (!recoverGrp.empty())
                        {
                            ImGui::Dummy(ImVec2(0, 10 * g_scale));
                            if (g_fontSub) ImGui::PushFont(g_fontSub);
                            ImGui::TextColored(kWarn, "%s", TR("Recover lost item"));
                            if (g_fontSub) ImGui::PopFont();
                            ml::ui::Widgets::GradientDivider(g_scale, 2.0f);
                            for (const auto& ps : recoverGrp) drawHighContrastCard(ps.lbl.c_str(), ps.col, ps.body.c_str(), kText);
                        }
                        if (rawSrc.find('+') != std::string::npos)
                        {
                            ImGui::PushTextWrapPos(0.0f);
                            ImGui::TextDisabled("%s", TR("Source lists may be summarized; +N means more entries were omitted."));
                            ImGui::PopTextWrapPos();
                        }
                    }
                    else
                    {
                        drawHighContrastCard(TR("Source not listed"), kGoldDim,
                                             TR("The catalog does not include a confirmed way to obtain this item."), kTextDim);
                    }
                    if (!spoilHide && !nearHit && !hasStaticCoord && !rawSrc.empty())
                    {
                        drawHighContrastCard(TR("No exact map location"), kGoldDim,
                                             TR("The catalog lists a way to obtain this item, but has no exact coordinates for a route marker."), kTextDim);
                    }
                    if (!spoilHide)
                    {
                        const bool sourceMissing = rawSrc.empty();
                        const char* reportLabel = TR(sourceMissing ? "Suggest an item source" : "Report incorrect source");
                        if (PrettyButton(reportLabel, false, nullptr, 10.0f, 3.0f, 4.0f))
                        {
                            char report[2048];
                            snprintf(report, sizeof report,
                                     "Master Looter source report\nItem: %s\nEnglish name: %s\nKey: %u\nCategory: %s\nCurrent source: %s\nSuggested correction: ",
                                     dispName, selItem->name.c_str(), selItem->key,
                                     TR(Checklist::CategoryName(Checklist::CategoryOf(*selItem))),
                                     sourceMissing ? "(not listed)" : rawSrc.c_str());
                            ImGui::SetClipboardText(report);
                            State::Get().Notify(TR("Source report copied to clipboard."), 2400);
                        }
                    }
                    if (!spoilHide)
                    {
                        Recipes::BuildIndex();
                        const std::vector<uint32_t>& usedIn = Recipes::UsedByIngredient(selItem->key);
                        if (!usedIn.empty())
                        {
                            ImGui::Dummy(ImVec2(0, 10.0f * g_scale));
                            CollectionSection(TR("Used in Recipes"));
                            const float chipMaxX = contentX0 + cardW;
                            const size_t maxShow = std::min<size_t>(usedIn.size(), 14);
                            for (size_t ui = 0; ui < maxShow; ++ui)
                            {
                                const Item* target = ItemDb::Find(usedIn[ui]);
                                if (!target) continue;
                                const char* tname = ItemDisplayName(target);
                                if (ui > 0)
                                {
                                    const ImVec2 tsz = ImGui::CalcTextSize(tname);
                                    if (ImGui::GetItemRectMax().x + tsz.x + 24.0f * g_scale + ImGui::GetStyle().ItemSpacing.x < chipMaxX)
                                        ImGui::SameLine();
                                }
                                ImGui::PushID(static_cast<int>(target->key) + 55800);
                                if (ml::ui::Widgets::FilterChip(tname, false, TierColor(target->tier), g_scale, 9.0f, 3.5f))
                                {
                                    s_ccSelKey = target->key;
                                    s_ccSelSetKey.clear();
                                    s_ccDetailScroll = true;
                                }
                                ImGui::PopID();
                            }
                            if (usedIn.size() > maxShow)
                                ImGui::TextDisabled("+%zu %s", usedIn.size() - maxShow, TR("more"));
                        }
                    }
                    ImGui::Spacing();
                    ImGui::PushTextWrapPos(0.0f);
                    ImGui::TextDisabled("%s", TR("Automatically marks when picked up or present in your inventory."));
                    ImGui::PopTextWrapPos();
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
        }
    }

    static ImVec2 ComputeCompassSize(const ImVec2& disp)
    {
        const float w = std::clamp(480.0f * g_scale, 300.0f, std::max(300.0f, disp.x - 40.0f));
        const float h = 38.0f * g_scale;
        return ImVec2(w, h);
    }

    static ImVec2 ComputeCompassPos(const RadarOptions& opt, const ImVec2& disp,
                                    float w, float h, float legacyTopY)
    {
        const float marginX = 12.0f * g_scale;
        const float marginY = 12.0f * g_scale;
        const float maxX = std::max(marginX, disp.x - w - marginX);
        const float maxY = std::max(marginY, disp.y - h - marginY);
        const float nx = (opt.compassPosX >= 0.0f) ? std::clamp(opt.compassPosX, 0.0f, 1.0f) : 0.5f;
        const float x = marginX + nx * (maxX - marginX);
        const float y = (opt.compassPosY >= 0.0f)
            ? (marginY + std::clamp(opt.compassPosY, 0.0f, 1.0f) * (maxY - marginY))
            : std::clamp(legacyTopY, marginY, maxY);
        return ImVec2(x, y);
    }

    static void DrawCompassPositionPreview(const RadarOptions& opt)
    {
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        if (disp.x < 100.0f || disp.y < 100.0f) return;
        const ImVec2 csz = opt.topCompass
            ? ComputeCompassSize(disp)
            : ImVec2(std::clamp(320.0f * g_scale, 240.0f * g_scale, std::min(560.0f * g_scale, std::max(240.0f * g_scale, disp.x - 24.0f * g_scale))),
                     46.0f * g_scale);
        const float legacyY = opt.topCompass ? (54.0f * g_scale) : (56.0f * g_scale);
        const ImVec2 p0 = ComputeCompassPos(opt, disp, csz.x, csz.y, legacyY);
        const ImVec2 p1(p0.x + csz.x, p0.y + csz.y);

        ImDrawList* fdl = ImGui::GetForegroundDrawList();
        const float round = opt.topCompass ? (8.0f * g_scale) : (csz.y * 0.5f);
        const ImVec4 acc = kGold;
        const ImU32 fillCol = ImGui::ColorConvertFloat4ToU32(ImVec4(acc.x, acc.y, acc.z, 0.16f));
        const ImU32 borderCol = ImGui::ColorConvertFloat4ToU32(ImVec4(acc.x, acc.y, acc.z, 0.85f));
        fdl->AddRectFilled(p0, p1, IM_COL32(14, 16, 20, 145), round);
        fdl->AddRectFilled(p0, p1, fillCol, round);
        fdl->AddRect(p0, p1, borderCol, round, 0, 1.5f * g_scale);

        const float midX = p0.x + csz.x * 0.5f;
        const float midY = p0.y + csz.y * 0.5f;
        fdl->AddTriangleFilled(ImVec2(midX, p0.y + 2.0f * g_scale),
                               ImVec2(midX - 4.0f * g_scale, p0.y + 8.0f * g_scale),
                               ImVec2(midX + 4.0f * g_scale, p0.y + 8.0f * g_scale),
                               borderCol);
        const char* lbl = TR("Compass preview");
        const ImVec2 tsz = ImGui::CalcTextSize(lbl);
        AddTextShadowed(fdl, nullptr, 0.0f, ImVec2(midX - tsz.x * 0.5f, midY - tsz.y * 0.5f),
                        ImGui::ColorConvertFloat4ToU32(kText), lbl);
    }

    static void CommitCompassReposition(float posX, float posY)
    {
        RadarOptions saveOpt = MapPins::GetOptions();
        saveOpt.compassPosX = posX;
        saveOpt.compassPosY = posY;
        MapPins::SetOptions(saveOpt);
        MapPins::SaveIfDirty(true);
    }

    static void DrawCompassRepositionMode()
    {
        ImGuiIO& io = ImGui::GetIO();
        const ImVec2 disp = io.DisplaySize;
        if (disp.x < 100.0f || disp.y < 100.0f) return;

        RadarOptions opt = MapPins::GetOptions();
        if (!g_repositionInit)
        {
            g_repositionPosX = opt.compassPosX;
            g_repositionPosY = opt.compassPosY;
            g_repositionInit = true;
            g_repositionDragging = false;
            g_repositionChanged = false;
            g_repositionSnappedX = false;
        }
        opt.compassPosX = g_repositionPosX;
        opt.compassPosY = g_repositionPosY;

        const float marginX = 12.0f * g_scale;
        const float marginY = 12.0f * g_scale;
        const ImVec2 csz = opt.topCompass
            ? ComputeCompassSize(disp)
            : ImVec2(std::clamp(320.0f * g_scale, 240.0f * g_scale, std::min(560.0f * g_scale, std::max(240.0f * g_scale, disp.x - 24.0f * g_scale))),
                     46.0f * g_scale);
        const float maxX = std::max(marginX, disp.x - csz.x - marginX);
        const float maxY = std::max(marginY, disp.y - csz.y - marginY);
        const float legacyY = opt.topCompass ? (54.0f * g_scale) : (56.0f * g_scale);
        ImVec2 p0 = ComputeCompassPos(opt, disp, csz.x, csz.y, legacyY);
        ImVec2 p1(p0.x + csz.x, p0.y + csz.y);

        const float hitPad = 4.0f * g_scale;
        ImGui::SetNextWindowPos(ImVec2(p0.x - hitPad, p0.y - hitPad), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(csz.x + hitPad * 2.0f, csz.y + hitPad * 2.0f), ImGuiCond_Always);
        const ImGuiWindowFlags dragFlags =
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBackground |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        bool dragHovered = false;
        if (ImGui::Begin("##ml_compass_drag", nullptr, dragFlags))
        {
            ImGui::InvisibleButton("##ml_compass_drag_btn", ImVec2(csz.x + hitPad * 2.0f, csz.y + hitPad * 2.0f));
            dragHovered = ImGui::IsItemHovered();
            if (dragHovered || ImGui::IsItemActive())
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);

            if (ImGui::IsItemActivated())
            {
                g_repositionDragging = true;
                g_repositionDragOffset = ImVec2(io.MousePos.x - p0.x, io.MousePos.y - p0.y);
            }
            if (ImGui::IsItemActive() && g_repositionDragging)
            {
                if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)
                {
                    const float targetX = io.MousePos.x - g_repositionDragOffset.x;
                    const float targetY = io.MousePos.y - g_repositionDragOffset.y;
                    const float centerLeftX = marginX + 0.5f * (maxX - marginX);
                    const float snapTol = 10.0f * g_scale;
                    g_repositionSnappedX = (!io.KeyShift && std::fabs(targetX - centerLeftX) <= snapTol);
                    const float finalX = std::clamp(g_repositionSnappedX ? centerLeftX : targetX, marginX, maxX);
                    const float finalY = std::clamp(targetY, marginY, maxY);
                    g_repositionPosX = (maxX > marginX) ? std::clamp((finalX - marginX) / (maxX - marginX), 0.0f, 1.0f) : 0.5f;
                    g_repositionPosY = (maxY > marginY) ? std::clamp((finalY - marginY) / (maxY - marginY), 0.0f, 1.0f) : 0.0f;
                    g_repositionChanged = true;
                    opt.compassPosX = g_repositionPosX;
                    opt.compassPosY = g_repositionPosY;
                    p0 = ComputeCompassPos(opt, disp, csz.x, csz.y, legacyY);
                    p1 = ImVec2(p0.x + csz.x, p0.y + csz.y);
                }
            }
            if (ImGui::IsItemDeactivated())
            {
                if (g_repositionDragging)
                {
                    g_repositionDragging = false;
                    g_repositionSnappedX = false;
                    if (g_repositionChanged)
                    {
                        CommitCompassReposition(g_repositionPosX, g_repositionPosY);
                        g_repositionChanged = false;
                    }
                }
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(2);

        ImDrawList* fdl = ImGui::GetForegroundDrawList();
        const ImVec4 acc = kGold;
        if (g_repositionSnappedX)
        {
            const float centerX = disp.x * 0.5f;
            const ImU32 guideCol = ImGui::ColorConvertFloat4ToU32(ImVec4(acc.x, acc.y, acc.z, 0.34f));
            fdl->AddLine(ImVec2(centerX, 0.0f), ImVec2(centerX, disp.y), guideCol, 1.0f * g_scale);
        }

        const float round = opt.topCompass ? (8.0f * g_scale) : (csz.y * 0.5f);
        const float bgAlpha = (g_repositionDragging || dragHovered) ? 0.24f : 0.16f;
        const float borderAlpha = (g_repositionDragging || dragHovered) ? 1.0f : 0.85f;
        const ImU32 fillCol = ImGui::ColorConvertFloat4ToU32(ImVec4(acc.x, acc.y, acc.z, bgAlpha));
        const ImU32 borderCol = ImGui::ColorConvertFloat4ToU32(ImVec4(acc.x, acc.y, acc.z, borderAlpha));
        fdl->AddRectFilled(p0, p1, IM_COL32(14, 16, 20, 175), round);
        fdl->AddRectFilled(p0, p1, fillCol, round);
        fdl->AddRect(p0, p1, borderCol, round, 0, ((g_repositionDragging || dragHovered) ? 2.0f : 1.5f) * g_scale);

        const float midX = p0.x + csz.x * 0.5f;
        const float midY = p0.y + csz.y * 0.5f;
        fdl->AddTriangleFilled(ImVec2(midX, p0.y + 2.0f * g_scale),
                               ImVec2(midX - 4.0f * g_scale, p0.y + 8.0f * g_scale),
                               ImVec2(midX + 4.0f * g_scale, p0.y + 8.0f * g_scale),
                               borderCol);
        const char* lbl = TR("Compass preview");
        const ImVec2 tsz = ImGui::CalcTextSize(lbl);
        AddTextShadowed(fdl, nullptr, 0.0f, ImVec2(midX - tsz.x * 0.5f, midY - tsz.y * 0.5f),
                        ImGui::ColorConvertFloat4ToU32(kText), lbl);

        // Compact floating mini-panel below (or above) the compass, clamped to screen bounds.
        const char* hintTxt = TR("Drag to move · Shift disables snap");
        const ImVec2 hintSz = ImGui::CalcTextSize(hintTxt);
        const char* doneLbl = TR("Done");
        const char* resetLbl = TR("Reset");
        const float btnPadX = 12.0f * g_scale;
        const float btnH = 26.0f * g_scale;
        const float doneW = std::max(72.0f * g_scale, ImGui::CalcTextSize(doneLbl).x + btnPadX * 2.0f);
        const float resetW = std::max(72.0f * g_scale, ImGui::CalcTextSize(resetLbl).x + btnPadX * 2.0f);
        const float gap = 8.0f * g_scale;
        const float panelPad = 10.0f * g_scale;
        const float rowBtnsW = doneW + gap + resetW;
        const float panelW = std::max(hintSz.x, rowBtnsW) + panelPad * 2.0f;
        const float panelH = panelPad + hintSz.y + 6.0f * g_scale + btnH + panelPad;

        float panelX = std::clamp(midX - panelW * 0.5f, marginX, std::max(marginX, disp.x - panelW - marginX));
        float panelY = p1.y + 10.0f * g_scale;
        if (panelY + panelH > disp.y - marginY)
            panelY = p0.y - 10.0f * g_scale - panelH;
        panelY = std::clamp(panelY, marginY, std::max(marginY, disp.y - panelH - marginY));

        bool exitRequested = g_repositionExitReq || ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        ImGui::SetNextWindowPos(ImVec2(panelX, panelY), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(panelW, panelH), ImGuiCond_Always);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.06f, 0.07f, 0.09f, 0.90f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(acc.x, acc.y, acc.z, 0.70f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f * g_scale);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f * g_scale);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(panelPad, panelPad));
        const ImGuiWindowFlags panelFlags =
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoFocusOnAppearing;
        if (ImGui::Begin("##ml_compass_reposition_panel", nullptr, panelFlags))
        {
            const float availW = ImGui::GetContentRegionAvail().x;
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (availW - hintSz.x) * 0.5f));
            ImGui::TextColored(kText, "%s", hintTxt);
            ImGui::Dummy(ImVec2(0.0f, 2.0f * g_scale));
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (availW - rowBtnsW) * 0.5f));
            if (PrettyButton(doneLbl, true, nullptr, 12.0f, 4.0f, 3.0f))
                exitRequested = true;
            ImGui::SameLine(0.0f, gap);
            if (PrettyButton(resetLbl, false, nullptr, 12.0f, 4.0f, 3.0f))
            {
                g_repositionPosX = 0.5f;
                g_repositionPosY = -1.0f;
                g_repositionSnappedX = false;
                g_repositionChanged = false;
                CommitCompassReposition(0.5f, -1.0f);
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);

        if (exitRequested)
        {
            if (g_repositionChanged)
            {
                CommitCompassReposition(g_repositionPosX, g_repositionPosY);
                g_repositionChanged = false;
            }
            g_repositionDragging = false;
            g_repositionSnappedX = false;
            g_repositionExitReq = false;
            g_repositionCompass = false;
        }
    }

    static void TabMapSettings()
    {
        RadarOptions opt = MapPins::GetOptions();
        bool optChanged = false;
        const ImU32 chipGold = ImGui::ColorConvertFloat4ToU32(kGold);
        const float mapChipMaxX = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
        auto sameLineIfFits = [&](float nextW) {
            if (ImGui::GetItemRectMax().x + nextW + ImGui::GetStyle().ItemSpacing.x < mapChipMaxX)
                ImGui::SameLine();
        };

        ml::ui::Widgets::SectionCardBegin("map_cfg_opts", TR("Map & Pins Behavior"), nullptr, g_fontSub, g_scale);
        optChanged |= CfgToggle(TR("Tracker HUD"), &opt.trackerHud);
        optChanged |= CfgToggle(TR("Auto-Pin Chests & Missing"), &opt.autoPinChests);
        optChanged |= CfgToggle(TR("Show Auto-Pins on World Map"), &opt.mapShowAutoPins);
        Help("Temporarily shows or hides automatic pins (chests, resources, creatures, collectibles) on the World Map without deleting them. Manual custom pins and the followed pin stay visible. Use 'Clear Auto Pins' to permanently delete saved auto-pins.");
        optChanged |= ml::ui::Widgets::SliderFloatUnit(TR("Map item radius"), &opt.mapItemRadius, 300.0f, 5000.0f, "%.0f m", nullptr, g_scale);
        ImGui::Spacing();
        if (PrettyButton(TR("Reset storage window"), false, nullptr, 10.0f, 4.5f, 3.0f))
        {
            opt.storagePosX  = -1.0f;
            opt.storagePosY  = -1.0f;
            opt.storageSizeW = -1.0f;
            opt.storageSizeH = -1.0f;
            optChanged = true;
            g_storageResetPending = true;
        }
        Help("Restores the Personal Storage transfer overlay to its default position and size.");
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("map_cfg_radar", TR("Tactical Radar & Compass"), nullptr, g_fontSub, g_scale);
        optChanged |= CfgToggle(TR("Radar HUD"), &opt.radarHud);
        optChanged |= CfgToggle(TR("Tactical Compass"), &opt.topCompass);
        {
            ImGui::Spacing();
            ImGui::TextColored(kGold, "%s", TR("Compass position"));
            Help("Adjust where the compass appears on screen. Position scales automatically with your resolution.");
            const ImVec2 disp = ImGui::GetIO().DisplaySize;
            const ImVec2 csz = ComputeCompassSize(disp);
            const float marginY = 12.0f * g_scale;
            const float maxY = std::max(marginY, disp.y - csz.y - marginY);
            const float legacyNormY = (maxY > marginY)
                ? std::clamp((54.0f * g_scale - marginY) / (maxY - marginY), 0.0f, 1.0f)
                : 0.0f;

            float posXPct = std::clamp(opt.compassPosX, 0.0f, 1.0f) * 100.0f;
            float posYPct = ((opt.compassPosY >= 0.0f) ? std::clamp(opt.compassPosY, 0.0f, 1.0f) : legacyNormY) * 100.0f;
            bool previewCompass = false;

            const float sliderW = std::min(320.0f * g_scale, std::max(140.0f * g_scale, ImGui::GetContentRegionAvail().x - 42.0f * g_scale));
            ImGui::SetNextItemWidth(sliderW);
            if (ImGui::SliderFloat(TR("Horizontal position"), &posXPct, 0.0f, 100.0f, "%.0f%%"))
            {
                opt.compassPosX = std::clamp(posXPct * 0.01f, 0.0f, 1.0f);
                optChanged = true;
            }
            previewCompass |= ImGui::IsItemActive() || ImGui::IsItemHovered();
            Help("0 = left, 50 = center, 100 = right. Scales with screen resolution.");

            ImGui::SetNextItemWidth(sliderW);
            if (ImGui::SliderFloat(TR("Vertical position"), &posYPct, 0.0f, 100.0f, "%.0f%%"))
            {
                opt.compassPosY = std::clamp(posYPct * 0.01f, 0.0f, 1.0f);
                optChanged = true;
            }
            previewCompass |= ImGui::IsItemActive() || ImGui::IsItemHovered();
            Help("0 = top, 50 = middle, 100 = bottom. Scales with screen resolution.");

            if (PrettyButton(TR("Reset position"), false, nullptr, 10.0f, 4.5f, 3.0f))
            {
                opt.compassPosX = 0.5f;
                opt.compassPosY = -1.0f;
                optChanged = true;
            }
            previewCompass |= ImGui::IsItemHovered();

            ImGui::SameLine();
            if (PrettyButton(TR("Move on screen"), false, nullptr, 10.0f, 4.5f, 3.0f))
            {
                MapPins::SetOptions(opt);
                optChanged = false;
                g_repositionPosX = opt.compassPosX;
                g_repositionPosY = opt.compassPosY;
                g_repositionInit = true;
                g_repositionDragging = false;
                g_repositionChanged = false;
                g_repositionSnappedX = false;
                g_repositionExitReq = false;
                g_repositionCompass = true;
                State::Get().menuWatch = false;
            }
            previewCompass |= ImGui::IsItemHovered();
            Help("Hide the menu and drag the compass directly on screen.");

            if (previewCompass && !g_repositionCompass)
                DrawCompassPositionPreview(opt);
            ImGui::Spacing();
        }
        optChanged |= CfgToggle(TR("Rotate with character"), &opt.radarRotateWithPlayer);
        optChanged |= CfgToggle(TR("Show static map items"), &opt.radarShowStatic);
        {
            const char* radarCorners[] = { TR("Top Left"), TR("Top Right"), TR("Bottom Left"), TR("Bottom Right") };
            ImGui::SetNextItemWidth(180.0f * g_scale);
            optChanged |= ImGui::Combo(TR("Radar corner"), &opt.radarCorner, radarCorners, 4);
        }
        optChanged |= ml::ui::Widgets::SliderFloatUnit(TR("Radar offset X"), &opt.radarOffsetX, 0.0f, 600.0f, "%.0f px", nullptr, g_scale);
        optChanged |= ml::ui::Widgets::SliderFloatUnit(TR("Radar offset Y"), &opt.radarOffsetY, 0.0f, 600.0f, "%.0f px", nullptr, g_scale);
        optChanged |= ml::ui::Widgets::SliderFloatUnit(TR("Radar size"), &opt.hudSize, 120.0f, 360.0f, "%.0f px", nullptr, g_scale);
        optChanged |= ml::ui::Widgets::SliderFloatUnit(TR("Radar range"), &opt.hudRange, 15.0f, 200.0f, "%.0f m", nullptr, g_scale);
        ImGui::Spacing();
        ImGui::TextDisabled(TR("Opened chests tracked: %d"), OpenedChests::Count());
        if (PrettyButton(TR("Mark chest opened"), false, nullptr, 10.0f, 4.5f, 3.0f))
            MarkNearestChestOpened();
        ImGui::SameLine();
        const ImVec4 clrBg(0.42f, 0.14f, 0.14f, 0.94f);
        ImGui::BeginDisabled(OpenedChests::Count() == 0);
        if (PrettyButton(TR("Clear opened chests"), false, &clrBg, 10.0f, 4.5f, 3.0f))
            OpenedChests::ClearAll();
        ImGui::EndDisabled();
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("map_cfg_appear", TR("Map icon appearance"), nullptr, g_fontSub, g_scale);
        ImGui::SetNextItemWidth(std::min(360.0f * g_scale, ImGui::GetContentRegionAvail().x));
        optChanged |= ImGui::SliderFloat(TR("Icon size"), &opt.mapIconSize, 12.0f, 40.0f, "%.0f px");
        ImGui::SetNextItemWidth(std::min(360.0f * g_scale, ImGui::GetContentRegionAvail().x));
        optChanged |= ImGui::SliderFloat(TR("Icon transparency"), &opt.mapIconAlpha, 0.35f, 1.0f, "%.0f%%");
        ImGui::SetNextItemWidth(std::min(360.0f * g_scale, ImGui::GetContentRegionAvail().x));
        optChanged |= ImGui::SliderInt(TR("Maximum map icons"), &opt.mapIconLimit, 50, 1000);
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("map_cfg_filters", TR("Map item filters"), nullptr, g_fontSub, g_scale);
        ImGui::TextColored(kGold, "%s", TR("Map item types"));
        for (int ci = 0; ci < static_cast<int>(ChecklistCat::Count); ++ci)
        {
            const ChecklistCat cat = static_cast<ChecklistCat>(ci);
            const uint32_t bit = 1u << ci;
            const bool active = (opt.mapItemCategoryMask & bit) != 0;
            const char* categoryName = TR(Checklist::CategoryName(cat));
            if (ci > 0) sameLineIfFits(ImGui::CalcTextSize(categoryName).x + 24.0f * g_scale);
            if (ml::ui::Widgets::FilterChip(categoryName, active, chipGold, g_scale, 10.0f, 4.5f))
            {
                opt.mapItemCategoryMask ^= bit;
                optChanged = true;
            }
        }
        ImGui::Spacing();
        ImGui::TextColored(kGold, "%s", TR("Map item rarity"));
        if (ml::ui::Widgets::FilterChip(TR("All rarities"), (opt.mapRarityMask & 0x3Fu) == 0x3Fu,
                                        chipGold, g_scale, 10.0f, 4.5f))
        {
            opt.mapRarityMask = 0x3Fu;
            optChanged = true;
        }
        for (int tier = 0; tier <= 5; ++tier)
        {
            char tierKey[48];
            snprintf(tierKey, sizeof tierKey, "%s %d", TR("Tier"), tier);
            const uint32_t bit = 1u << tier;
            const bool active = (opt.mapRarityMask & bit) != 0;
            sameLineIfFits(ImGui::CalcTextSize(tierKey).x + 24.0f * g_scale);
            if (ml::ui::Widgets::FilterChip(tierKey, active, TierColor(tier), g_scale, 10.0f, 4.5f))
            {
                opt.mapRarityMask ^= bit;
                optChanged = true;
            }
        }
        ImGui::Spacing();
        ImGui::TextColored(kGold, "%s", TR("Saved map filters"));
        for (int slot = 0; slot < 3; ++slot)
        {
            ImGui::PushID(7600 + slot);
            char saveLabel[32], useLabel[32];
            snprintf(saveLabel, sizeof saveLabel, "%s %d", TR("Save filter"), slot + 1);
            snprintf(useLabel, sizeof useLabel, "%s %d", TR("Use filter"), slot + 1);
            if (slot) ImGui::SameLine();
            if (PrettyButton(saveLabel, false, nullptr, 9.0f, 4.0f, 3.0f))
            {
                opt.mapItemPresetMasks[slot] = opt.mapItemCategoryMask;
                optChanged = true;
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(opt.mapItemPresetMasks[slot] == 0);
            if (PrettyButton(useLabel, opt.mapItemPresetMasks[slot] == opt.mapItemCategoryMask, nullptr, 9.0f, 4.0f, 3.0f))
            {
                opt.mapItemCategoryMask = opt.mapItemPresetMasks[slot];
                optChanged = true;
            }
            ImGui::EndDisabled();
            ImGui::PopID();
        }
        ml::ui::Widgets::SectionCardEnd(g_scale);

        if (optChanged) MapPins::SetOptions(opt);
    }

    static void TabMap()
    {
        const loot::Status s = loot::GetStatus();
        static loot::Nearby nearRows[loot::kNearbyRows];
        const int nearN = loot::CopyNearby(nearRows, loot::kNearbyRows);
        static bool s_hideOwnedPins = false;
        static bool s_showBlacksmithLayer = false;
        static bool s_showShopLayer = false;
        static char s_circuitNameBuf[64] = "";
        static int  s_selCircuitIdx = 0;

        RadarOptions opt = MapPins::GetOptions();
        const ImU32 chipGold = ImGui::ColorConvertFloat4ToU32(kGold);

        // Progress summary & quick layer chips
        const ChecklistStats colStats = Checklist::ComputeStats();
        const float colFrac = colStats.total > 0 ? static_cast<float>(colStats.owned) / static_cast<float>(colStats.total) : 0.0f;
        {
            ImGui::TextColored(kGold, "%s", TR("World & Collectibles"));
            ImGui::SameLine(0.0f, 12.0f * g_scale);
            ImGui::TextDisabled(TR("%d / %d collected (%.0f%%)"), colStats.owned, colStats.total, colFrac * 100.0f);
            ImGui::SameLine(0.0f, 14.0f * g_scale);
            ImGui::TextDisabled(TR("Nearby: %d  |  Missing nearby: %d"), nearN, s.missingNearby);
        }

        const float mapChipMaxX = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
        auto sameLineIfFits = [&](float nextW) {
            if (ImGui::GetItemRectMax().x + nextW + ImGui::GetStyle().ItemSpacing.x < mapChipMaxX)
                ImGui::SameLine();
        };
        if (ml::ui::Widgets::FilterChip(TR("Hide already collected"), s_hideOwnedPins, chipGold, g_scale, 11.0f, 4.5f))
            s_hideOwnedPins = !s_hideOwnedPins;
        sameLineIfFits(ImGui::CalcTextSize(TR("Show Blacksmiths")).x + 24.0f * g_scale);
        if (ml::ui::Widgets::FilterChip(TR("Show Blacksmiths"), s_showBlacksmithLayer, chipGold, g_scale, 10.0f, 4.5f))
            s_showBlacksmithLayer = !s_showBlacksmithLayer;
        sameLineIfFits(ImGui::CalcTextSize(TR("Show Shops")).x + 24.0f * g_scale);
        if (ml::ui::Widgets::FilterChip(TR("Show Shops"), s_showShopLayer, chipGold, g_scale, 10.0f, 4.5f))
            s_showShopLayer = !s_showShopLayer;
        sameLineIfFits(220.0f * g_scale);
        if (s.hasPos)
            ImGui::TextDisabled(TR("Player: %.1f, %.1f, %.1f"), s.playerX, s.playerY, s.playerZ);
        else
            ImGui::TextDisabled(TR("Waiting for player coordinates in world..."));

        const std::vector<MapPin> pins = MapPins::Snapshot();
        static float s_pxPerM = 1.6f;
        static float s_panX = 0.0f, s_panZ = 0.0f;
        static bool s_gameMapWasOpen = false;
        static bool s_gameSpanBaselineSet = false;
        static float s_gameZoomAtOpen = 1.0f;
        const ml::game::WorldMapSnapshot gameMap = ml::game::ReadWorldMapSnapshot();
        const bool gameSpanAvailable = std::isfinite(gameMap.mapSpan) &&
            gameMap.mapSpan >= 0.05f && gameMap.mapSpan <= 10.0f;
        if (gameMap.known && gameMap.open)
        {
            if (gameSpanAvailable && !s_gameSpanBaselineSet)
            {
                s_gameZoomAtOpen = 2.4f / gameMap.mapSpan;
                s_gameSpanBaselineSet = true;
            }
            s_gameMapWasOpen = true;
        }
        else if (s_gameMapWasOpen)
        {
            s_gameMapWasOpen = false;
            s_gameSpanBaselineSet = false;
            s_panX = 0.0f;
            s_panZ = 0.0f;
        }

        // Mini-map & Saved Pins at the TOP of the Journal Map tab
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float mapW = std::max(240.0f, totalW * 0.56f);
        const float listW = std::max(180.0f, totalW - mapW - ImGui::GetStyle().ItemSpacing.x);
        const float mapAreaH = std::clamp(ImGui::GetContentRegionAvail().y * 0.54f, 260.0f * g_scale, 460.0f * g_scale);

        if (ImGui::BeginChild("##map_canvas_pane", ImVec2(mapW, mapAreaH), ImGuiChildFlags_Borders))
        {
            if (ImGui::SmallButton(TR("Recenter"))) { s_panX = 0.0f; s_panZ = 0.0f; }
            ImGui::SameLine();
            const bool fitPinsRequested = ImGui::SmallButton(TR("Frame pins"));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(130 * g_scale);
            ImGui::SliderFloat(TR("Zoom"), &s_pxPerM, 0.25f, 6.0f, "%.2fx");
            ImGui::SameLine();
            if (s_gameMapWasOpen && gameSpanAvailable && s_gameSpanBaselineSet)
                ImGui::TextDisabled(TR("Game map zoom: %.2fx"), 2.4f / gameMap.mapSpan);
            else if (s_gameMapWasOpen)
                ImGui::TextDisabled(TR("Game map detected; native scale unavailable"));
            else
                ImGui::TextDisabled(TR("Drag to pan, wheel to zoom"));

            const ImVec2 avail = ImGui::GetContentRegionAvail();
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const ImVec2 canvasSize(std::max(180.0f, avail.x), std::max(220.0f, avail.y));
            const ImVec2 p1(p0.x + canvasSize.x, p0.y + canvasSize.y);
            if (fitPinsRequested)
            {
                float minX = s.hasPos ? s.playerX : 0.0f, maxX = minX;
                float minZ = s.hasPos ? s.playerZ : 0.0f, maxZ = minZ;
                bool anyPin = false;
                for (const MapPin& pin : pins)
                {
                    if (s_hideOwnedPins && pin.itemKey != 0 && Checklist::IsOwned(pin.itemKey)) continue;
                    minX = std::min(minX, pin.x); maxX = std::max(maxX, pin.x);
                    minZ = std::min(minZ, pin.z); maxZ = std::max(maxZ, pin.z);
                    anyPin = true;
                }
                if (anyPin)
                {
                    const float spanX = std::max(80.0f, maxX - minX);
                    const float spanZ = std::max(80.0f, maxZ - minZ);
                    s_pxPerM = std::clamp(std::min((canvasSize.x - 56.0f * g_scale) / spanX,
                                                   (canvasSize.y - 56.0f * g_scale) / spanZ), 0.25f, 8.0f);
                    const float centerX = (minX + maxX) * 0.5f;
                    const float centerZ = (minZ + maxZ) * 0.5f;
                    s_panX = centerX - (s.hasPos ? s.playerX : 0.0f);
                    s_panZ = centerZ - (s.hasPos ? s.playerZ : 0.0f);
                }
                else { s_panX = 0.0f; s_panZ = 0.0f; }
            }
            ImGui::InvisibleButton("##worldmap_canvas", canvasSize);
            const bool hovered = ImGui::IsItemHovered();
            if (hovered && ImGui::GetIO().MouseWheel != 0.0f)
                s_pxPerM = std::clamp(s_pxPerM * (ImGui::GetIO().MouseWheel > 0 ? 1.15f : 0.87f), 0.2f, 8.0f);
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
            {
                const ImVec2 delta = ImGui::GetIO().MouseDelta;
                const float zoomRatio = s_gameMapWasOpen && gameSpanAvailable && s_gameSpanBaselineSet
                    ? std::clamp((2.4f / gameMap.mapSpan) / s_gameZoomAtOpen, 0.25f, 4.0f) : 1.0f;
                const float pxPerM = s_pxPerM * zoomRatio;
                s_panX -= delta.x / pxPerM;
                s_panZ += delta.y / pxPerM;
            }

            const float gameZoomRatio = s_gameMapWasOpen && gameSpanAvailable && s_gameSpanBaselineSet
                ? std::clamp((2.4f / gameMap.mapSpan) / s_gameZoomAtOpen, 0.25f, 4.0f) : 1.0f;
            const float mapPxPerM = s_pxPerM * gameZoomRatio;

            const float nativeCenterX = s_gameMapWasOpen ? gameMap.mapOriginX : (s.hasPos ? s.playerX : 0.0f);
            const float nativeCenterZ = s_gameMapWasOpen ? gameMap.mapOriginZ : (s.hasPos ? s.playerZ : 0.0f);
            const float cxWorld = nativeCenterX + s_panX;
            const float czWorld = nativeCenterZ + s_panZ;
            const ImVec2 mid((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);

            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(p0, p1, true);
            dl->AddRectFilled(p0, p1, IM_COL32(10, 12, 15, 240));

            // 50 m coordinate grid
            const float stepPx = 50.0f * mapPxPerM;
            if (stepPx >= 14.0f)
            {
                const float offX = std::fmod(-cxWorld * mapPxPerM, stepPx);
                const float offY = std::fmod(czWorld * mapPxPerM, stepPx);
                for (float gx = mid.x + offX - stepPx * std::ceil((mid.x - p0.x) / stepPx); gx <= p1.x; gx += stepPx)
                    dl->AddLine(ImVec2(gx, p0.y), ImVec2(gx, p1.y), IM_COL32(65, 55, 40, 72));
                for (float gy = mid.y + offY - stepPx * std::ceil((mid.y - p0.y) / stepPx); gy <= p1.y; gy += stepPx)
                    dl->AddLine(ImVec2(p0.x, gy), ImVec2(p1.x, gy), IM_COL32(65, 55, 40, 72));
            }

            auto toScreen = [&](float wx, float wz) -> ImVec2 {
                return ImVec2(mid.x + (wx - cxWorld) * mapPxPerM, mid.y - (wz - czWorld) * mapPxPerM);
            };
            auto inViewport = [&](ImVec2 sp) -> bool {
                return sp.x >= p0.x - 32.0f && sp.x <= p1.x + 32.0f && sp.y >= p0.y - 40.0f && sp.y <= p1.y + 40.0f;
            };

            const ImVec2 mouse = ImGui::GetIO().MousePos;
            const char* hoverTip = nullptr;
            char hoverBuf[192] = "";

            // Live nearby dots (viewport-culled)
            for (int i = 0; i < nearN; ++i)
            {
                const bool isCorpse = nearRows[i].isCorpse || (std::strcmp(nearRows[i].klass, "corpse") == 0);
                if (isCorpse && (!nearRows[i].loot || nearRows[i].retired)) continue;
                const bool isChest = (nearRows[i].pinKind == static_cast<int>(PinKind::Chest));
                if (!nearRows[i].loot && !isChest && !nearRows[i].checklistMissing &&
                    (nearRows[i].retired || nearRows[i].itemKey == 0))
                    continue;
                if (s_hideOwnedPins && !nearRows[i].checklistMissing && nearRows[i].itemKey && Checklist::IsOwned(nearRows[i].itemKey))
                    continue;
                const ImVec2 sp = toScreen(nearRows[i].x, nearRows[i].z);
                if (!inViewport(sp)) continue;
                const PinKind pk = static_cast<PinKind>(std::clamp(nearRows[i].pinKind, 0, 4));
                const ImU32 col = nearRows[i].checklistMissing
                    ? ImGui::ColorConvertFloat4ToU32(kGold)
                    : (nearRows[i].loot ? ImGui::ColorConvertFloat4ToU32(kGood) : PinColor(pk, false));
                dl->AddCircleFilled(sp, nearRows[i].checklistMissing ? 5.0f : 3.2f, col);
                if (hovered && std::fabs(mouse.x - sp.x) <= 6.0f && std::fabs(mouse.y - sp.y) <= 6.0f)
                {
                    snprintf(hoverBuf, sizeof hoverBuf, "%s (%.1fm)%s", nearRows[i].name, nearRows[i].dist, nearRows[i].checklistMissing ? " [Checklist]" : "");
                    hoverTip = hoverBuf;
                }
            }

            // Saved pins (viewport-culled + optional hide-collected filter)
            for (const MapPin& pin : pins)
            {
                const bool pinOwned = (pin.itemKey != 0 && Checklist::IsOwned(pin.itemKey));
                if (s_hideOwnedPins && pinOwned) continue;
                const ImVec2 sp = toScreen(pin.x, pin.z);
                const bool followed = (opt.followedPin == pin.id);
                if (followed && s.hasPos)
                {
                    const ImVec2 pp = toScreen(s.playerX, s.playerZ);
                    DrawDottedLine(dl, pp, sp, ImGui::ColorConvertFloat4ToU32(kGold), 8.5f * g_scale);
                }
                if (!inViewport(sp)) continue;
                const ImU32 col = followed ? ImGui::ColorConvertFloat4ToU32(kCrimsonHi) : PinColor(pin.kind, false);
                DrawTeardropPin(dl, sp, (followed ? 10.5f : 7.8f) * g_scale, col, followed);

                if (followed && s.hasPos)
                {
                    const float d = std::sqrt((pin.x - s.playerX) * (pin.x - s.playerX) + (pin.z - s.playerZ) * (pin.z - s.playerZ));
                    char pill[48];
                    snprintf(pill, sizeof pill, TR("GO THERE -> %.0fm"), d);
                    const ImVec2 ts = ImGui::CalcTextSize(pill);
                    const ImVec2 b0(sp.x - ts.x * 0.5f - 10 * g_scale, sp.y + 6 * g_scale);
                    const ImVec2 b1(sp.x + ts.x * 0.5f + 10 * g_scale, b0.y + ts.y + 8 * g_scale);
                    dl->AddRectFilled(b0, b1, ImGui::ColorConvertFloat4ToU32(kCrimsonHi), 3.0f * g_scale);
                    dl->AddRect(b0, b1, ImGui::ColorConvertFloat4ToU32(kGold), 3.0f * g_scale, 0, 1.1f);
                    dl->AddText(ImVec2(b0.x + 10 * g_scale, b0.y + 4 * g_scale), ImGui::ColorConvertFloat4ToU32(kText), pill);
                }

                if (hovered && std::fabs(mouse.x - sp.x) <= 12.0f && std::fabs(mouse.y - (sp.y - 10.0f)) <= 16.0f)
                {
                    const float d = s.hasPos ? std::sqrt((pin.x - s.playerX) * (pin.x - s.playerX) + (pin.z - s.playerZ) * (pin.z - s.playerZ)) : 0.0f;
                    snprintf(hoverBuf, sizeof hoverBuf, "%s [%s] (%.1fm)%s%s", pin.name, TR(MapPins::KindName(pin.kind)), d, pin.note[0] ? "\n" : "", pin.note);
                    hoverTip = hoverBuf;
                }
            }

            // Chain GPS Route visualization on map canvas (#2)
            if (s_routeActive && s_routeIdx < s_routeStops.size())
            {
                for (size_t ri = s_routeIdx; ri < s_routeStops.size(); ++ri)
                {
                    const ImVec2 sp = toScreen(s_routeStops[ri].x, s_routeStops[ri].z);
                    if (ri + 1 < s_routeStops.size())
                    {
                        const ImVec2 spN = toScreen(s_routeStops[ri + 1].x, s_routeStops[ri + 1].z);
                        if (inViewport(sp) || inViewport(spN))
                            DrawDottedLine(dl, sp, spN, IM_COL32(216, 185, 121, 165), 7.5f * g_scale);
                    }
                    if (!inViewport(sp)) continue;
                    const bool isCur = (ri == s_routeIdx);
                    dl->AddCircleFilled(sp, (isCur ? 7.0f : 4.5f) * g_scale,
                                        isCur ? ImGui::ColorConvertFloat4ToU32(kGold) : IM_COL32(216, 185, 121, 160), 16);
                    char numBuf[12];
                    snprintf(numBuf, sizeof numBuf, "%zu", ri + 1);
                    dl->AddText(ImVec2(sp.x + 8.0f * g_scale, sp.y - 7.0f * g_scale), ImGui::ColorConvertFloat4ToU32(kGold), numBuf);
                }
            }

            // Blacksmith & Shop index layers (#5, viewport-culled + right-click to GPS)
            if (s_showBlacksmithLayer || s_showShopLayer)
            {
                static std::vector<Checklist::StationCoord> s_forgeCoords, s_shopCoords;
                static uint64_t s_stVer = 0;
                const uint64_t cver = Checklist::Version();
                if (s_stVer != cver)
                {
                    s_stVer = cver;
                    s_forgeCoords = Checklist::ListCoordsBySource("Ferreiro");
                    s_shopCoords  = Checklist::ListCoordsBySource("Loja");
                }
                auto drawStationLayer = [&](const std::vector<Checklist::StationCoord>& list, ImU32 fillCol, const char* kindLbl) {
                    const float r = 5.5f * g_scale;
                    for (const auto& sc : list)
                    {
                        const ImVec2 sp = toScreen(sc.x, sc.z);
                        if (!inViewport(sp)) continue;
                        dl->AddQuadFilled(ImVec2(sp.x, sp.y - r), ImVec2(sp.x + r, sp.y), ImVec2(sp.x, sp.y + r), ImVec2(sp.x - r, sp.y), fillCol);
                        dl->AddQuad(ImVec2(sp.x, sp.y - r), ImVec2(sp.x + r, sp.y), ImVec2(sp.x, sp.y + r), ImVec2(sp.x - r, sp.y), IM_COL32(20, 18, 16, 220), 1.2f);
                        if (hovered && std::fabs(mouse.x - sp.x) <= r + 4.0f && std::fabs(mouse.y - sp.y) <= r + 4.0f)
                        {
                            const float d = s.hasPos ? hypotf(sc.x - s.playerX, sc.z - s.playerZ) : 0.0f;
                            snprintf(hoverBuf, sizeof hoverBuf, "%s (%.0fm)\n%s", kindLbl, d, TR("Right-click to set GPS"));
                            hoverTip = hoverBuf;
                            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
                            {
                                const uint32_t pid = MapPins::AddPin(sc.x, sc.y, sc.z, PinKind::Custom, 0, kindLbl, TranslateCoordSource(sc.source), 0.0f);
                                if (pid) MapPins::FollowPin(pid);
                                events::SetWorldMapPin(sc.x, sc.y, sc.z, 0);
                            }
                        }
                    }
                };
                if (s_showBlacksmithLayer) drawStationLayer(s_forgeCoords, IM_COL32(212, 154, 74, 240), TR("Blacksmith"));
                if (s_showShopLayer)       drawStationLayer(s_shopCoords,  IM_COL32(94, 156, 118, 240), TR("Shop / Vendor"));
            }

            // Depleted resource respawn countdown rings (#6, viewport-culled)
            {
                static loot::DepletedNode s_depBuf[64];
                const int depN = loot::CopyDepletedNodes(s_depBuf, 64);
                const DWORD nowDep = GetTickCount();
                for (int di = 0; di < depN; ++di)
                {
                    const loot::DepletedNode& dn = s_depBuf[di];
                    const ImVec2 sp = toScreen(dn.x, dn.z);
                    if (!inViewport(sp)) continue;
                    const uint32_t elapsed = nowDep - dn.harvestedAtMs;
                    const uint32_t est = dn.estRespawnMs ? dn.estRespawnMs : 180000;
                    const float remFrac = std::clamp(1.0f - static_cast<float>(elapsed) / static_cast<float>(est), 0.05f, 1.0f);
                    const ImU32 ringCol = (dn.kind == 1) ? IM_COL32(212, 154, 74, 220) : IM_COL32(94, 156, 118, 220);
                    DrawArcRing(dl, sp, 10.5f * g_scale, remFrac, IM_COL32(45, 42, 38, 175), ringCol, 2.4f * g_scale);
                    dl->AddCircleFilled(sp, 3.0f * g_scale, ringCol, 12);
                    if (hovered && std::fabs(mouse.x - sp.x) <= 11.0f * g_scale && std::fabs(mouse.y - sp.y) <= 11.0f * g_scale)
                    {
                        const uint32_t remMs = (elapsed < est) ? (est - elapsed) : 0;
                        const unsigned remSec = remMs / 1000;
                        snprintf(hoverBuf, sizeof hoverBuf, TR("%s (Respawn ~%um %02us)"),
                                 dn.name, remSec / 60, remSec % 60);
                        hoverTip = hoverBuf;
                    }
                }
            }

            // Player gold arrow marker
            if (s.hasPos)
            {
                const ImVec2 pp = toScreen(s.playerX, s.playerZ);
                dl->AddTriangleFilled(
                    ImVec2(pp.x, pp.y - 8 * g_scale),
                    ImVec2(pp.x - 6 * g_scale, pp.y + 6 * g_scale),
                    ImVec2(pp.x + 6 * g_scale, pp.y + 6 * g_scale),
                    ImGui::ColorConvertFloat4ToU32(kGold));
                dl->AddTriangleFilled(
                    ImVec2(pp.x, pp.y + 2 * g_scale),
                    ImVec2(pp.x - 4 * g_scale, pp.y + 6 * g_scale),
                    ImVec2(pp.x + 4 * g_scale, pp.y + 6 * g_scale),
                    IM_COL32(24, 20, 16, 255));
            }

            dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(kBronze));
            dl->PopClipRect();
            if (hoverTip) ImGui::SetTooltip("%s", hoverTip);
        }
        ImGui::EndChild();

        ImGui::SameLine();
        if (ImGui::BeginChild("##map_pins_pane", ImVec2(listW, mapAreaH), ImGuiChildFlags_Borders))
        {
            int visCount = 0;
            for (const MapPin& pin : pins)
            {
                if (s_hideOwnedPins && pin.itemKey != 0 && Checklist::IsOwned(pin.itemKey)) continue;
                ++visCount;
            }
            ImGui::Text(TR("Saved Pins (%d)"), visCount);
            ml::ui::Widgets::GradientDivider(g_scale, 2.0f);
            if (visCount == 0)
            {
                ml::ui::Widgets::DrawEmptyState(TR("Saved Pins"), TR("No pins saved yet. Pin your position or enable Auto-Pin."), g_fontSub, g_scale, 110.0f);
            }
            else
            {
                static const PinKind kOrder[] = { PinKind::Collectible, PinKind::Chest, PinKind::Resource, PinKind::Creature, PinKind::Custom };
                for (PinKind grpKind : kOrder)
                {
                    int grpCnt = 0;
                    for (const MapPin& pin : pins)
                    {
                        if (pin.kind != grpKind) continue;
                        if (s_hideOwnedPins && pin.itemKey != 0 && Checklist::IsOwned(pin.itemKey)) continue;
                        ++grpCnt;
                    }
                    if (grpCnt == 0) continue;

                    char hdr[64];
                    snprintf(hdr, sizeof hdr, "%s (%d)##grp%d", TR(MapPins::KindName(grpKind)), grpCnt, static_cast<int>(grpKind));
                    if (ImGui::CollapsingHeader(hdr, ImGuiTreeNodeFlags_DefaultOpen))
                    {
                        for (const MapPin& pin : pins)
                        {
                            if (pin.kind != grpKind) continue;
                            if (s_hideOwnedPins && pin.itemKey != 0 && Checklist::IsOwned(pin.itemKey)) continue;
                            ImGui::PushID(static_cast<int>(pin.id));
                            const bool followed = (opt.followedPin == pin.id);
                            const float d = s.hasPos
                                ? std::sqrt((pin.x - s.playerX) * (pin.x - s.playerX) + (pin.z - s.playerZ) * (pin.z - s.playerZ))
                                : 0.0f;
                            ImGui::TextColored(followed ? kGold : kText, "%s", pin.name);
                            ImGui::SameLine();
                            if (s.hasPos) ImGui::TextDisabled("(%.0fm)", d);
                            if (pin.note[0]) ImGui::TextDisabled("  %s", pin.note);
                            if (ImGui::SmallButton(followed ? TR("Unfollow") : TR("Follow")))
                            {
                                MapPins::FollowPin(followed ? 0 : pin.id);
                                opt = MapPins::GetOptions();
                            }
                            ImGui::SameLine();
                            if (ImGui::SmallButton(TR("Center")))
                            {
                                s_panX = pin.x - (s.hasPos ? s.playerX : 0.0f);
                                s_panZ = pin.z - (s.hasPos ? s.playerZ : 0.0f);
                            }
                            ImGui::SameLine();
                            if (ImGui::SmallButton(TR("Delete"))) MapPins::RemovePin(pin.id);
                            ImGui::Separator();
                            ImGui::PopID();
                        }
                    }
                }
            }
        }
        ImGui::EndChild();

        // Operational Map Actions below the mini-map (Routes, Stations, Pin Position)
        ImGui::Spacing();
        ml::ui::Widgets::SectionCardBegin("map_ops_routes", TR("Routes & Navigation"), nullptr, g_fontSub, g_scale);
        {
            const ChecklistCat activeCat = static_cast<ChecklistCat>(std::clamp(s_ccCat, 0, static_cast<int>(ChecklistCat::Count) - 1));
            if (PrettyButton(TR("Route: Active Category"), false, nullptr, 11.0f, 4.5f, 3.0f))
            {
                std::vector<RouteStop> catStops;
                for (const CachedItemMeta& m : Checklist::Catalog())
                {
                    if (!m.item || m.cat != activeCat || Checklist::IsOwned(m.item->key)) continue;
                    Checklist::ItemCoord ic{};
                    if (Checklist::CoordsOf(m.item->key, &ic) && IsAcquireCoord(ic))
                        catStops.push_back({ m.item->key, ic.x, ic.y, ic.z, ItemDisplayName(m.item) });
                }
                StartChainRoute(TR(Checklist::CategoryName(activeCat)), std::move(catStops), s.playerX, s.playerZ, s.hasPos);
            }
            sameLineIfFits(ImGui::CalcTextSize(TR("Route: Pinned Goals")).x + 26.0f * g_scale);
            if (PrettyButton(TR("Route: Pinned Goals"), false, nullptr, 11.0f, 4.5f, 3.0f))
            {
                EnsureWishlistLoaded();
                std::vector<RouteStop> gStops;
                for (const WishlistGoal& g : s_wishlistGoals)
                {
                    if (Checklist::IsOwned(g.key)) continue;
                    Checklist::ItemCoord ic{};
                    const Item* gi = ItemDb::Find(g.key);
                    if (gi && Checklist::CoordsOf(g.key, &ic) && IsAcquireCoord(ic))
                        gStops.push_back({ g.key, ic.x, ic.y, ic.z, ItemDisplayName(gi) });
                }
                StartChainRoute(TR("Pinned Goals"), std::move(gStops), s.playerX, s.playerZ, s.hasPos);
            }
            sameLineIfFits(ImGui::CalcTextSize(TR("Nearest Blacksmith")).x + 26.0f * g_scale);
            const ImVec4 forgeBg(0.42f, 0.28f, 0.12f, 0.94f);
            if (PrettyButton(TR("Nearest Blacksmith"), false, &forgeBg, 11.0f, 4.5f, 3.0f))
            {
                Checklist::StationCoord sc{};
                if (Checklist::FindNearestBySource("Ferreiro", s.hasPos ? s.playerX : 0.0f, s.hasPos ? s.playerZ : 0.0f, &sc))
                {
                    const uint32_t pid = MapPins::AddPin(sc.x, sc.y, sc.z, PinKind::Custom, 0, TR("Blacksmith"), TranslateCoordSource(sc.source), 0.0f);
                    if (pid) MapPins::FollowPin(pid);
                    events::SetWorldMapPin(sc.x, sc.y, sc.z, 0);
                    s_showBlacksmithLayer = true;
                    State::Get().Notify(TR("GPS set to nearest Blacksmith."), 2400);
                }
                else
                {
                    State::Get().Notify(TR("No Blacksmith coordinates indexed."), 2200);
                }
            }
            sameLineIfFits(ImGui::CalcTextSize(TR("Nearest Shop")).x + 26.0f * g_scale);
            const ImVec4 shopBg(0.14f, 0.34f, 0.24f, 0.94f);
            if (PrettyButton(TR("Nearest Shop"), false, &shopBg, 11.0f, 4.5f, 3.0f))
            {
                Checklist::StationCoord sc{};
                if (Checklist::FindNearestBySource("Loja", s.hasPos ? s.playerX : 0.0f, s.hasPos ? s.playerZ : 0.0f, &sc))
                {
                    const uint32_t pid = MapPins::AddPin(sc.x, sc.y, sc.z, PinKind::Custom, 0, TR("Shop / Vendor"), TranslateCoordSource(sc.source), 0.0f);
                    if (pid) MapPins::FollowPin(pid);
                    events::SetWorldMapPin(sc.x, sc.y, sc.z, 0);
                    s_showShopLayer = true;
                    State::Get().Notify(TR("GPS set to nearest Shop."), 2400);
                }
                else
                {
                    State::Get().Notify(TR("No Shop coordinates indexed."), 2200);
                }
            }
            if (s.hasPos)
            {
                sameLineIfFits(ImGui::CalcTextSize(TR("Add Stop Here")).x + 26.0f * g_scale);
                if (PrettyButton(TR("Add Stop Here"), false, nullptr, 11.0f, 4.5f, 3.0f))
                {
                    char stName[48];
                    snprintf(stName, sizeof stName, "%s #%zu", TR("Stop"), s_routeStops.size() + 1);
                    s_routeStops.push_back({ 0, s.playerX, s.playerY, s.playerZ, stName });
                    if (!s_routeActive) { s_routeActive = true; NavigateToRouteStop(0); }
                    else State::Get().Notify(TR("Added stop to active route."), 1800);
                }
            }
            if (s_routeActive && s_routeIdx < s_routeStops.size())
            {
                sameLineIfFits(280.0f * g_scale);
                ImGui::TextColored(kGold, TR("Route %zu/%zu: %s"), s_routeIdx + 1, s_routeStops.size(), s_routeStops[s_routeIdx].name.c_str());
                ImGui::SameLine();
                if (PrettyButton(TR("Next Stop"), false, nullptr, 10.0f, 4.0f, 3.0f))
                    NavigateToRouteStop(s_routeIdx + 1);
                ImGui::SameLine();
                const ImVec4 stopBg(0.42f, 0.14f, 0.14f, 0.94f);
                if (PrettyButton(TR("Stop Route"), false, &stopBg, 10.0f, 4.0f, 3.0f))
                    StopChainRoute();
            }

            // Saved Circuits Bar
            EnsureSavedCircuitsLoaded();
            if (!s_savedCircuits.empty() || !s_routeStops.empty())
            {
                if (!s_savedCircuits.empty())
                {
                    s_selCircuitIdx = std::clamp(s_selCircuitIdx, 0, static_cast<int>(s_savedCircuits.size()) - 1);
                    const auto& curC = s_savedCircuits[s_selCircuitIdx];
                    char preview[96];
                    snprintf(preview, sizeof preview, "%s (%zu)", curC.name.c_str(), curC.stops.size());
                    ImGui::SetNextItemWidth(200.0f * g_scale);
                    if (ImGui::BeginCombo("##saved_circuits", preview))
                    {
                        for (int ci = 0; ci < static_cast<int>(s_savedCircuits.size()); ++ci)
                        {
                            char itemLbl[96];
                            snprintf(itemLbl, sizeof itemLbl, "%s (%zu)##circ_%d", s_savedCircuits[ci].name.c_str(), s_savedCircuits[ci].stops.size(), ci);
                            if (ImGui::Selectable(itemLbl, s_selCircuitIdx == ci)) s_selCircuitIdx = ci;
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::SameLine();
                    if (PrettyButton(TR("Load Circuit"), false, nullptr, 10.0f, 4.0f, 3.0f))
                    {
                        const SavedCircuit& sc = s_savedCircuits[s_selCircuitIdx];
                        StartChainRoute(sc.name.c_str(), sc.stops, s.playerX, s.playerZ, s.hasPos);
                    }
                    ImGui::SameLine();
                    const ImVec4 delBg(0.42f, 0.14f, 0.14f, 0.94f);
                    if (PrettyButton(TR("Delete"), false, &delBg, 10.0f, 4.0f, 3.0f))
                    {
                        s_savedCircuits.erase(s_savedCircuits.begin() + s_selCircuitIdx);
                        SaveCircuitsFile();
                        s_selCircuitIdx = 0;
                    }
                }
                if (!s_routeStops.empty())
                {
                    if (!s_savedCircuits.empty()) sameLineIfFits(290.0f * g_scale);
                    ImGui::SetNextItemWidth(160.0f * g_scale);
                    ImGui::InputTextWithHint("##circ_name", TR("Circuit name..."), s_circuitNameBuf, sizeof s_circuitNameBuf);
                    ImGui::SameLine();
                    if (PrettyButton(TR("Save Circuit"), false, nullptr, 10.0f, 4.0f, 3.0f))
                    {
                        const char* nm = s_circuitNameBuf[0] ? s_circuitNameBuf : (s_routeTitle.empty() ? TR("Custom Circuit") : s_routeTitle.c_str());
                        SaveOrReplaceCircuit(nm, s_routeStops);
                        s_circuitNameBuf[0] = 0;
                        State::Get().Notify(TR("Circuit saved!"), 2200);
                    }
                }
            }
        }
        ml::ui::Widgets::SectionCardEnd(g_scale);

        ml::ui::Widgets::SectionCardBegin("map_ops_pins", TR("Pin Position"), nullptr, g_fontSub, g_scale);
        static char s_pinName[64] = "";
        static char s_pinNote[96] = "";
        static int  s_pinKind = 0;
        const char* kindLabels[] = {
            TR("Custom"), TR("Chest"), TR("Resource"), TR("Creature"), TR("Collectible")
        };
        ImGui::SetNextItemWidth(160 * g_scale);
        ImGui::InputTextWithHint("##pinname", TR("Pin name"), s_pinName, sizeof s_pinName);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(160 * g_scale);
        ImGui::InputTextWithHint("##pinnote", TR("Note (optional)"), s_pinNote, sizeof s_pinNote);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120 * g_scale);
        ImGui::Combo("##pinkind", &s_pinKind, kindLabels, static_cast<int>(PinKind::Count));
        ImGui::SameLine();
        ImGui::BeginDisabled(!s.hasPos);
        if (PrettyButton(TR("Pin at Player"), false, nullptr, 11.0f, 5.0f, 3.0f))
        {
            const PinKind k = static_cast<PinKind>(std::clamp(s_pinKind, 0, static_cast<int>(PinKind::Count) - 1));
            const char* nm = s_pinName[0] ? s_pinName : TR(MapPins::KindName(k));
            MapPins::AddPin(s.playerX, s.playerY, s.playerZ, k, Checklist::TrackedKey(), nm, s_pinNote, 0.0f);
            s_pinName[0] = 0;
            s_pinNote[0] = 0;
        }
        ImGui::SameLine();
        if (PrettyButton(TR("Pin closest missing"), true, nullptr, 11.0f, 5.0f, 3.0f))
        {
            RadarCache::SpatialIndex& idx = RadarCache::HudCache();
            idx.EnsureLoaded();
            RadarCache::StaticQuery sq{};
            sq.px = s.playerX;
            sq.pz = s.playerZ;
            sq.categoryMask = (1u << static_cast<int>(ChecklistCat::Count)) - 1u;
            sq.rarityMask = 0x3Fu;
            sq.hideOwned = true;
            sq.hideOpenedChests = false;
            sq.acquireOnly = true;
            RadarCache::StaticNode nearest{};
            if (idx.FindNearestStatic(sq, 0.0f, Checklist::Version(), OpenedChests::Version(), &nearest))
            {
                const Item* nit = ItemDb::Find(nearest.key);
                const char* bName = nit ? ItemDisplayName(nit) : nearest.name.c_str();
                const uint32_t pid = MapPins::AddPin(nearest.x, nearest.y, nearest.z, PinKind::Collectible, nearest.key, bName, "", 2.0f);
                if (pid) MapPins::FollowPin(pid);
                Checklist::SetTrackedKey(nearest.key);
            }
            else
            {
                State::Get().Notify(TR("No missing collectible coordinates nearby."));
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (PrettyButton(TR("Clear Auto Pins"), false, nullptr, 11.0f, 5.0f, 3.0f)) MapPins::ClearAutoPins();
        ml::ui::Widgets::SectionCardEnd(g_scale);
    }

    struct DiscoveryToastItem { uint32_t key; DWORD until; };

    static bool DrawDiscoveryToast(const RadarOptions& opt)
    {
        static std::vector<DiscoveryToastItem> s_queue;
        const std::vector<uint32_t> fresh = Checklist::ConsumeDiscoveries();
        const DWORD now = GetTickCount();
        for (uint32_t k : fresh)
        {
            if (!opt.discoveryToast) continue;
            const Item* discovered = ItemDb::Find(k);
            if (!discovered) continue;
            const int category = static_cast<int>(Checklist::CategoryOf(*discovered));
            if (category < 0 || category >= static_cast<int>(ChecklistCat::Count) ||
                (opt.discoveryCategoryMask & (1u << category)) == 0) continue;
            const DWORD start = s_queue.empty() ? now : std::max(now, s_queue.back().until);
            s_queue.push_back({ k, start + 4500 });
            if (s_queue.size() > 6) s_queue.erase(s_queue.begin());
        }
        while (!s_queue.empty() && static_cast<LONG>(s_queue.front().until - now) <= 0)
            s_queue.erase(s_queue.begin());
        if (!opt.discoveryToast || s_queue.empty()) return false;

        const DiscoveryToastItem& cur = s_queue.front();
        const LONG left = static_cast<LONG>(cur.until - now);
        if (left > 4500) return false;
        const Item* it = ItemDb::Find(cur.key);
        if (!it) return false;

        const float fadeIn  = std::clamp((4500 - left) / 350.0f, 0.0f, 1.0f);
        const float fadeOut = std::clamp(left / 600.0f, 0.0f, 1.0f);
        const float alpha   = std::min(fadeIn, fadeOut);

        const ChecklistStats cs = Checklist::ComputeStats();
        const ChecklistCat cat = Checklist::CategoryOf(*it);
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        const float w = 310.0f * g_scale;
        const float h = 76.0f * g_scale;
        const float pad = 22.0f * g_scale;
        const bool right  = (opt.toastCorner == 1 || opt.toastCorner == 3);
        const bool bottom = (opt.toastCorner == 2 || opt.toastCorner == 3);
        const ImVec2 pos(right ? (disp.x - w - pad) : pad, bottom ? (disp.y - h - pad) : pad);

        ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.90f * alpha);
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f * g_scale);
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kGold.x, kGold.y, kGold.z, alpha));
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                       ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav;
        if (ImGui::Begin("##ml_toast", nullptr, flags))
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 wp = ImGui::GetWindowPos();
            dl->AddRectFilled(wp, ImVec2(wp.x + 5 * g_scale, wp.y + h), Vec4AlphaU32(kCrimsonHi, alpha));
            const ImVec2 mc(wp.x + 30 * g_scale, wp.y + h * 0.5f);
            dl->AddCircleFilled(mc, 18 * g_scale, IM_COL32(39, 33, 28, static_cast<int>(240 * alpha)));
            dl->AddCircle(mc, 18 * g_scale, ScaleColorAlpha(TierColor(it->tier), alpha), 24, 1.8f * g_scale);
            {
                const float ir = 15.0f * g_scale;
                DrawItemVisual(dl, ImVec2(mc.x - ir, mc.y - ir), ImVec2(mc.x + ir, mc.y + ir),
                               cat, Vec4AlphaU32(kGold, alpha), it, false, true, ir, alpha);
            }

            ImFont* bodyFont = ImGui::GetFont();
            const float bodySize = ImGui::GetFontSize();
            ImFont* smFont = g_fontSmall ? g_fontSmall : bodyFont;
            const float smSize = smFont->FontSize;
            const float textX = wp.x + 56.0f * g_scale;
            const float textMaxW = std::max(40.0f * g_scale, (wp.x + w - 10.0f * g_scale) - textX);

            char line1[128], line2[256], line3[192];
            FitCardLabelBuf(bodyFont, bodySize, TR("NEW COLLECTION PIECE!"), textMaxW, line1, sizeof line1);
            FitCardLabelBuf(smFont, smSize, ItemDisplayName(it), textMaxW, line2, sizeof line2);
            char line3Raw[96];
            snprintf(line3Raw, sizeof line3Raw, "%s  (%d / %d)", TR(Checklist::CategoryName(cat)), cs.owned, cs.total);
            FitCardLabelBuf(smFont, smSize, line3Raw, textMaxW, line3, sizeof line3);

            dl->PushClipRect(ImVec2(textX, wp.y + 4.0f * g_scale), ImVec2(wp.x + w - 8.0f * g_scale, wp.y + h - 4.0f * g_scale), true);
            AddTextShadowed(dl, bodyFont, bodySize, ImVec2(textX, wp.y + 8.0f * g_scale), Vec4AlphaU32(kGold, alpha), line1);
            AddTextShadowed(dl, smFont, smSize, ImVec2(textX, wp.y + 31.0f * g_scale), Vec4AlphaU32(kText, alpha), line2);
            AddTextShadowed(dl, smFont, smSize, ImVec2(textX, wp.y + 51.0f * g_scale), Vec4AlphaU32(kTextDim, alpha), line3);
            dl->PopClipRect();
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        return (bottom && right);
    }

    static void DrawNearbyPopIn(const RadarOptions& opt, bool toastBottomRight)
    {
        if (!s_popState.active || s_popState.items.empty())
        {
            s_popState.wasHovered = false;
            return;
        }
        const std::vector<PopInItem>& items = s_popState.items;
        const float fadeAlpha = s_popState.fadeAlpha;
        const float timeFrac  = s_popState.timeFrac;

        const State& st = State::Get();
        const bool interactive = st.Captures();
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        const float popW = 432.0f * g_scale;
        const float rowH = 72.0f * g_scale;
        const float hdrH = 38.0f * g_scale;
        const float popH = hdrH + static_cast<float>(items.size()) * (rowH + 6.0f * g_scale) + 14.0f * g_scale;
        const float padX = 22.0f * g_scale;
        const float padY = toastBottomRight ? (112.0f * g_scale) : (22.0f * g_scale);
        const ImVec2 pos(disp.x - popW - padX, disp.y - popH - padY);

        ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(popW, popH), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.96f * fadeAlpha);
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, fadeAlpha);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * g_scale, 8 * g_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 11.0f * g_scale);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f * g_scale);
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kGold.x, kGold.y, kGold.z, 0.80f * fadeAlpha));
        ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav;
        if (!interactive) flags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing;

        // Also detect clicks when the OS/game cursor is visible (e.g. inventory/cursor mode while menu is closed/minimized)
        static bool s_lbtnWas = false;
        const bool lbtnDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        const bool osClick = (!interactive && lbtnDown && !s_lbtnWas && State::ForegroundIsOurs());
        s_lbtnWas = lbtnDown;
        POINT osPt{};
        bool hasOsPt = false;
        if (osClick)
        {
            CURSORINFO ci{}; ci.cbSize = sizeof ci;
            if (GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING))
            {
                if (GetCursorPos(&osPt))
                {
                    ScreenToClient(GetForegroundWindow(), &osPt);
                    hasOsPt = true;
                }
            }
        }

        s_popState.wasHovered = false;
        if (ImGui::Begin("##ml_nearby_popin", nullptr, flags))
        {
            s_popState.wasHovered = interactive && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 wp = ImGui::GetWindowPos();
            dl->AddRectFilled(wp, ImVec2(wp.x + popW, wp.y + hdrH), IM_COL32(21, 20, 25, static_cast<int>(242 * fadeAlpha)), 11.0f * g_scale, ImDrawFlags_RoundCornersTop);
            dl->AddRectFilled(wp, ImVec2(wp.x + popW, wp.y + hdrH), IM_COL32(118, 16, 20, static_cast<int>(170 * fadeAlpha)), 11.0f * g_scale, ImDrawFlags_RoundCornersTop);
            // Subtle 20s countdown bar along header bottom edge in Official Gold
            dl->AddRectFilled(ImVec2(wp.x + 2.0f * g_scale, wp.y + hdrH - 2.5f * g_scale),
                              ImVec2(wp.x + 2.0f * g_scale + (popW - 4.0f * g_scale) * timeFrac, wp.y + hdrH),
                              IM_COL32(230, 209, 171, static_cast<int>(235 * fadeAlpha)));

            ImFont* bodyFont = ImGui::GetFont();
            const float bodySize = ImGui::GetFontSize();
            ImFont* smFont = g_fontSmall ? g_fontSmall : bodyFont;
            const float smSize = smFont->FontSize;

            char hdrLbl[64];
            snprintf(hdrLbl, sizeof hdrLbl, "%s (%d)", TR("Nearby Items"), static_cast<int>(items.size()));
            const char* hintTxt = TR("Click to view details");
            const ImVec2 hHintTs = smFont->CalcTextSizeA(smSize, FLT_MAX, 0.0f, hintTxt);
            const float titleX = wp.x + 12.0f * g_scale;
            const float hintX = std::max(titleX + 110.0f * g_scale, wp.x + popW - hHintTs.x - 12.0f * g_scale);
            const float titleMaxW = std::max(40.0f * g_scale, hintX - titleX - 8.0f * g_scale);
            char hdrFit[160];
            FitCardLabelBuf(bodyFont, bodySize, hdrLbl, titleMaxW, hdrFit, sizeof hdrFit);

            AddTextShadowed(dl, bodyFont, bodySize,
                            ImVec2(titleX, wp.y + (hdrH - bodySize) * 0.5f),
                            Vec4AlphaU32(kGold, fadeAlpha), hdrFit);
            AddTextShadowed(dl, smFont, smSize,
                            ImVec2(hintX, wp.y + (hdrH - smSize) * 0.5f),
                            IM_COL32(234, 230, 220, static_cast<int>(255 * fadeAlpha)), hintTxt);
            ImGui::SetCursorScreenPos(ImVec2(wp.x + 12.0f * g_scale, wp.y + hdrH + 4.0f * g_scale));

            size_t rowIdx = 0;
            for (size_t i = 0; i < items.size(); ++i)
            {
                const Item* it = ItemDb::Find(items[i].key);
                if (!it) continue;
                ImGui::SetCursorScreenPos(ImVec2(wp.x + 12.0f * g_scale, wp.y + hdrH + 4.0f * g_scale + static_cast<float>(rowIdx) * (rowH + 6.0f * g_scale)));
                ++rowIdx;
                const bool owned = Checklist::IsOwned(it->key);
                const bool spoilHide = (opt.noSpoilers && !owned);
                const ImU32 tierCol = ScaleColorAlpha(spoilHide ? IM_COL32(87, 77, 64, 200) : TierColor(it->tier), fadeAlpha);
                ImGui::PushID(static_cast<int>(it->key) + 94000);
                const ImVec2 r0 = ImGui::GetCursorScreenPos();
                const ImVec2 r1(wp.x + popW - 12.0f * g_scale, r0.y + rowH);
                bool trig = false;
                if (interactive)
                {
                    if (ImGui::InvisibleButton("##poprow", ImVec2(r1.x - r0.x, rowH))) trig = true;
                }
                else
                {
                    ImGui::Dummy(ImVec2(r1.x - r0.x, rowH));
                    if (hasOsPt && osPt.x >= r0.x && osPt.x <= r1.x && osPt.y >= r0.y && osPt.y <= r1.y) trig = true;
                }
                const bool hov = interactive && ImGui::IsItemHovered();
                dl->AddRectFilled(r0, r1,
                                  hov ? IM_COL32(42, 36, 26, static_cast<int>(240 * fadeAlpha))
                                      : IM_COL32(14, 15, 17, static_cast<int>(240 * fadeAlpha)),
                                  7.0f * g_scale);
                dl->AddRect(r0, r1,
                            hov ? Vec4AlphaU32(kGold, fadeAlpha)
                                : ScaleColorAlpha(TierTintAlpha(it->tier, spoilHide ? 110 : 185), fadeAlpha),
                            7.0f * g_scale, 0, (hov ? 1.6f : 1.2f) * g_scale);
                dl->AddRectFilled(r0, ImVec2(r0.x + 3.5f * g_scale, r1.y), tierCol, 2.0f * g_scale);

                const float ir = 23.0f * g_scale;
                const ImVec2 ic(r0.x + 31 * g_scale, r0.y + rowH * 0.5f);
                dl->AddCircleFilled(ic, ir,
                                    spoilHide ? IM_COL32(28, 36, 40, static_cast<int>(180 * fadeAlpha))
                                              : ScaleColorAlpha(TierTintAlpha(it->tier, 36), fadeAlpha),
                                    28);
                DrawItemVisual(dl, ImVec2(ic.x - ir, ic.y - ir), ImVec2(ic.x + ir, ic.y + ir),
                               Checklist::CategoryOf(*it), tierCol, it, true, owned, 6.0f * g_scale, fadeAlpha, spoilHide);
                const bool isGoalItem = IsWishlisted(it->key);
                const bool isSetItem = (FindSetForItem(it->key) != nullptr);
                const char* popBadge = nullptr;
                ImU32 popBadgeBg = 0, popBadgeFg = 0;
                if (isGoalItem && !spoilHide)
                {
                    popBadge   = TR("GOAL");
                    popBadgeBg = IM_COL32(130, 74, 14, static_cast<int>(245 * fadeAlpha));
                    popBadgeFg = IM_COL32(255, 242, 200, static_cast<int>(255 * fadeAlpha));
                }
                else if (!owned && !spoilHide)
                {
                    if (isSetItem)
                    {
                        popBadge   = TR("SET PIECE");
                        popBadgeBg = IM_COL32(147, 19, 19, static_cast<int>(235 * fadeAlpha));
                        popBadgeFg = IM_COL32(247, 218, 168, static_cast<int>(255 * fadeAlpha));
                    }
                    else
                    {
                        popBadge   = TR("NEW");
                        popBadgeBg = IM_COL32(34, 88, 52, static_cast<int>(235 * fadeAlpha));
                        popBadgeFg = IM_COL32(118, 224, 156, static_cast<int>(255 * fadeAlpha));
                    }
                }
                const float badgePadW = popBadge ? (smFont->CalcTextSizeA(smSize, FLT_MAX, 0.0f, popBadge).x + 22.0f * g_scale) : 0.0f;

                const float lineX = r0.x + 62.0f * g_scale;
                const float clipMaxX = std::max(r0.x + 80.0f * g_scale, r1.x - 38.0f * g_scale - badgePadW);
                const float lineMaxW = std::max(24.0f * g_scale, clipMaxX - lineX - 2.0f * g_scale);
                dl->PushClipRect(ImVec2(r0.x + 60.0f * g_scale, r0.y), ImVec2(clipMaxX, r1.y), true);

                char line1[256];
                FitCardLabelBuf(bodyFont, bodySize, spoilHide ? "???" : ItemDisplayName(it), lineMaxW, line1, sizeof line1);
                AddTextShadowed(dl, bodyFont, bodySize, ImVec2(lineX, r0.y + 7.0f * g_scale),
                                Vec4AlphaU32(kText, fadeAlpha), line1);

                char tline[80], line2[128];
                snprintf(tline, sizeof tline, "%s %d \xC2\xB7 %s", TR("Tier"), it->tier, TR(TierNameKey(it->tier)));
                FitCardLabelBuf(smFont, smSize, spoilHide ? "???" : tline, lineMaxW, line2, sizeof line2);
                AddTextShadowed(dl, smFont, smSize, ImVec2(lineX, r0.y + 29.0f * g_scale),
                                spoilHide ? Vec4AlphaU32(kTextDim, fadeAlpha) : tierCol, line2);

                char dsub[64], line3[96];
                snprintf(dsub, sizeof dsub, "%.0f m \xC2\xB7 %s", items[i].dist, CardinalDir(items[i].dx, items[i].dz));
                const float line3Y = r0.y + 48.0f * g_scale;
                DrawMiniPin(dl, ImVec2(r0.x + 68.0f * g_scale, line3Y + smSize * 0.50f),
                            5.2f * g_scale, Vec4AlphaU32(kGold, fadeAlpha));
                FitCardLabelBuf(smFont, smSize, dsub, std::max(20.0f * g_scale, clipMaxX - (r0.x + 78.0f * g_scale) - 2.0f * g_scale), line3, sizeof line3);
                AddTextShadowed(dl, smFont, smSize, ImVec2(r0.x + 78.0f * g_scale, line3Y),
                                Vec4AlphaU32(kGold, fadeAlpha), line3);
                dl->PopClipRect();
                if (popBadge)
                {
                    const ImVec2 bsz = smFont->CalcTextSizeA(smSize, FLT_MAX, 0.0f, popBadge);
                    const ImVec2 bp0(r1.x - 36 * g_scale - bsz.x - 14 * g_scale, r0.y + 8 * g_scale);
                    const ImVec2 bp1(r1.x - 36 * g_scale, bp0.y + bsz.y + 5 * g_scale);
                    dl->AddRectFilled(bp0, bp1, popBadgeBg, 4.0f * g_scale);
                    AddTextShadowed(dl, smFont, smSize, ImVec2(bp0.x + 7 * g_scale, bp0.y + 2.5f * g_scale), popBadgeFg, popBadge);
                }
                DrawCheckBadge(dl, ImVec2(r1.x - 19 * g_scale, r0.y + rowH * 0.5f), 9.5f * g_scale, owned, false, fadeAlpha);

                if (trig) OpenItemDetails(it->key);
                ImGui::PopID();
            }
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(4);
    }

    static bool s_lastToastBR = false;

    static const char* RadarCardinalLabel(int idx, bool /*ptLang*/)
    {
        static const char* kKeys[] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
        return TR(kKeys[idx & 7]);
    }

    static float WrapAnglePi(float a)
    {
        return game::WrapAnglePi(a);
    }

    static bool GetActiveHeadingYaw(const loot::Status& ls, float* yawOut)
    {
        if (!yawOut) return false;
        float camYaw = 0.0f;
        if (game::CameraYawRad(&camYaw))
        {
            *yawOut = camYaw;
            return true;
        }
        if (ls.hasYaw && std::isfinite(ls.playerYaw))
        {
            *yawOut = ls.playerYaw;
            return true;
        }
        return false;
    }

    static void RefreshCombinedRadarSnapshot(const RadarOptions& opt, const loot::Status& ls,
                                             std::vector<RadarCache::RadarMarker>& outMarkers)
    {
        RadarCache::HudCache().EnsureLoaded();

        static std::vector<MapPin> s_pinSnap;
        static uint64_t s_pinSnapVer = UINT64_MAX;
        const uint64_t pinVer = MapPins::Version();
        if (s_pinSnapVer != pinVer)
        {
            s_pinSnapVer = pinVer;
            s_pinSnap = MapPins::Snapshot();
        }

        static loot::Nearby s_nearBuf[loot::kNearbyRows];
        static RadarCache::LiveInput s_liveBuf[loot::kNearbyRows];
        const int nearN = (ls.started && ls.actorManager) ? loot::CopyNearby(s_nearBuf, loot::kNearbyRows) : 0;
        int liveN = 0;
        for (int i = 0; i < nearN; ++i)
        {
            const loot::Nearby& n = s_nearBuf[i];
            const bool isCorpse = n.isCorpse || (std::strcmp(n.klass, "corpse") == 0);
            if (isCorpse && (!n.loot || n.retired)) continue;
            const bool isChest = (n.pinKind == static_cast<int>(PinKind::Chest));
            if (!n.loot && !isChest && !n.checklistMissing && (n.retired || n.itemKey == 0)) continue;

            RadarCache::LiveInput& li = s_liveBuf[liveN++];
            li = RadarCache::LiveInput{};
            li.eid = n.eid;
            li.itemKey = n.itemKey;
            li.kind = static_cast<PinKind>(std::clamp(n.pinKind, 0, static_cast<int>(PinKind::Count) - 1));
            li.x = n.x; li.y = n.y; li.z = n.z; li.dist = n.dist;
            li.lootable = n.loot;
            li.missing = n.checklistMissing;
            li.isChest = isChest;
            li.isCorpse = isCorpse;
            li.retired = n.retired;
            li.name = n.name;
            if (n.itemKey)
            {
                if (const Item* it = ItemDb::Find(n.itemKey))
                {
                    li.tier = std::clamp(it->tier, 0, 5);
                    li.category = static_cast<int>(Checklist::CategoryOf(*it));
                    li.isGoalNeed = Checklist::MatchesActiveGoalNeed(*it);
                }
            }
        }

        RadarCache::RouteTargetInput rti{};
        const CraftRoute::Status crs = CraftRoute::GetStatus();
        if (crs.active && crs.hasTarget)
        {
            rti.active = true;
            rti.itemKey = crs.targetKey;
            rti.x = crs.tx; rti.y = crs.ty; rti.z = crs.tz;
            rti.isStation = (crs.phase == CraftRoute::Phase::Crafting);
            rti.label = crs.targetLabel.c_str();
        }

        RadarCache::HudCache().BuildCombinedSnapshot(
            ls.hasPos, ls.playerX, ls.playerY, ls.playerZ,
            opt, s_liveBuf, liveN, s_pinSnap, rti,
            Checklist::Version(), OpenedChests::Version(), outMarkers);
    }

    static ImU32 RadarMarkerAccent(const RadarCache::RadarMarker& m)
    {
        if (m.isRouteTarget) return ImGui::ColorConvertFloat4ToU32(kCrimsonHi);
        if (m.isFollowed)    return ImGui::ColorConvertFloat4ToU32(kGold);
        if (m.itemKey)       return TierColor(m.tier);
        return PinColor(m.kind, m.isMissing);
    }

    static bool DrawTopTacticalCompass(const RadarOptions& opt, const loot::Status& ls,
                                       const std::vector<RadarCache::RadarMarker>& markers,
                                       const std::string& lang,
                                       const ActiveNavigationTarget& nav)
    {
        if (!IsPlayableSessionStatus(ls)) return false;
        const State& st = State::Get();
        if (st.menuOpen && !st.menuWatch) return false;
        if (IsGameUiBlockingHud(st)) return false;
        if (!opt.topCompass && !nav.active) return false;

        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        const bool interactive = st.Captures();

        // Compact pill mode when topCompass is disabled: directional bezel driven by active camera Yaw.
        if (!opt.topCompass)
        {
            const bool hasDistance = nav.hasCoords && ls.hasPos;
            const float dx = hasDistance ? nav.x - ls.playerX : 0.0f;
            const float dz = hasDistance ? nav.z - ls.playerZ : 0.0f;
            const float dist = hasDistance ? std::sqrt(dx * dx + dz * dz) : 0.0f;
            float headingYaw = 0.0f;
            const bool hasHeading = hasDistance && GetActiveHeadingYaw(ls, &headingYaw);
            const float ang = hasDistance
                ? game::RelativeBearingRad(ls.playerX, ls.playerZ, nav.x, nav.z, hasHeading ? headingYaw : 0.0f)
                : 0.0f;

            char dTxt[32];
            FormatDist(dist, dTxt, sizeof dTxt);
            char line[160];
            if (nav.kind == NavTargetKind::ChainRoute)
            {
                if (hasDistance)
                    snprintf(line, sizeof line, "%s %zu/%zu: %s  \xC2\xB7  %s (%s)",
                             TR("Route"), nav.routeIndex, nav.routeTotal, nav.label.c_str(), dTxt, CardinalDir(dx, dz));
                else
                    snprintf(line, sizeof line, "%s %zu/%zu: %s",
                             TR("Route"), nav.routeIndex, nav.routeTotal, nav.label.c_str());
            }
            else if (nav.kind == NavTargetKind::CraftRoute)
            {
                if (hasDistance)
                    snprintf(line, sizeof line, "%s: %s  \xC2\xB7  %s (%s)",
                             TR("Auto-GPS"), nav.label.c_str(), dTxt, CardinalDir(dx, dz));
                else
                    snprintf(line, sizeof line, "%s: %s", TR("Auto-GPS"), nav.label.c_str());
            }
            else if (hasDistance)
            {
                snprintf(line, sizeof line, "%s  \xC2\xB7  %s (%s)", nav.label.c_str(), dTxt, CardinalDir(dx, dz));
            }
            else
            {
                snprintf(line, sizeof line, "%s", nav.label.c_str());
            }

            const ImVec2 lsz = ImGui::CalcTextSize(line);
            const float w = std::clamp(lsz.x + 96.0f * g_scale + (interactive ? 28.0f * g_scale : 0.0f), 240.0f * g_scale, 560.0f * g_scale);
            const float h = 46.0f * g_scale;

            ImGui::SetNextWindowPos(ComputeCompassPos(opt, disp, w, h, 56.0f * g_scale), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
            ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav;
            if (!interactive) flags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing;

            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, h * 0.5f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * g_scale, 5.0f * g_scale));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f * g_scale);
            ImGui::PushStyleColor(ImGuiCol_Border, nav.kind == NavTargetKind::CraftRoute ? kCrimsonHi : kGold);
            ImGui::SetNextWindowBgAlpha(0.88f);
            if (ImGui::Begin("##ml_compass", nullptr, flags))
            {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 wp = ImGui::GetWindowPos();
                const ImVec2 ac(wp.x + 24.0f * g_scale, wp.y + h * 0.5f);
                const float circleR = 16.0f * g_scale;
                dl->AddCircleFilled(ac, circleR, IM_COL32(14, 18, 22, 220), 28);
                dl->AddCircleFilled(ImVec2(ac.x, ac.y - 1.5f * g_scale), 12.8f * g_scale, IM_COL32(128, 42, 43, 105), 28);
                dl->AddCircle(ac, circleR, ImGui::ColorConvertFloat4ToU32(nav.kind == NavTargetKind::CraftRoute ? kCrimsonHi : kGold), 24, 1.35f * g_scale);
                if (hasDistance)
                {
                    const float sn = std::sin(ang), cs = std::cos(ang);
                    const float arrowScale = 1.45f * g_scale;
                    auto rot = [&](float lx, float ly) -> ImVec2 {
                        return ImVec2(ac.x + (lx * cs - ly * sn) * arrowScale, ac.y + (lx * sn + ly * cs) * arrowScale);
                    };
                    const ImVec2 local[] = {
                        ImVec2(0.0f, -8.0f), ImVec2(3.8f, 1.0f), ImVec2(1.25f, 0.0f),
                        ImVec2(1.25f, 6.2f), ImVec2(-1.25f, 6.2f), ImVec2(-1.25f, 0.0f),
                        ImVec2(-3.8f, 1.0f)
                    };
                    ImVec2 arrowPts[IM_ARRAYSIZE(local)];
                    for (int i = 0; i < IM_ARRAYSIZE(local); ++i)
                        arrowPts[i] = rot(local[i].x, local[i].y);
                    dl->AddConvexPolyFilled(arrowPts, IM_ARRAYSIZE(arrowPts), IM_COL32(235, 224, 197, 205));
                    for (int i = 0; i < IM_ARRAYSIZE(arrowPts); ++i)
                        dl->AddLine(arrowPts[i], arrowPts[(i + 1) % IM_ARRAYSIZE(arrowPts)], IM_COL32(255, 237, 196, 235), 1.35f * g_scale);
                    dl->AddLine(arrowPts[0], arrowPts[6], IM_COL32(255, 255, 255, 205), 1.4f * g_scale);
                    dl->AddLine(arrowPts[0], arrowPts[4], IM_COL32(255, 255, 255, 140), 1.35f * g_scale);
                }
                else
                {
                    dl->AddCircleFilled(ac, 3.2f * g_scale, ImGui::ColorConvertFloat4ToU32(kGold));
                }
                const float textX = wp.x + 50.0f * g_scale;
                const float textRight = wp.x + w - (interactive ? 42.0f : 12.0f) * g_scale;
                ImFont* bodyFont = ImGui::GetFont();
                const float bodySize = ImGui::GetFontSize();
                char fittedLine[320];
                FitCardLabelBuf(bodyFont, bodySize, line, std::max(24.0f * g_scale, textRight - textX), fittedLine, sizeof fittedLine);
                dl->PushClipRect(ImVec2(textX, wp.y), ImVec2(std::max(textX, textRight), wp.y + h), true);
                AddTextShadowed(dl, bodyFont, bodySize, ImVec2(textX, wp.y + (h - ImGui::GetTextLineHeight()) * 0.5f),
                                ImGui::ColorConvertFloat4ToU32(kText), fittedLine);
                dl->PopClipRect();
                if (interactive)
                {
                    const ImVec2 closeSize(24.0f * g_scale, 26.0f * g_scale);
                    const ImVec2 closePos(wp.x + w - closeSize.x - 10.0f * g_scale,
                                          wp.y + (h - closeSize.y) * 0.5f);
                    ImGui::SetCursorScreenPos(closePos);
                    const bool closeClicked = ImGui::InvisibleButton("##cmp_stop", closeSize);
                    const bool closeHovered = ImGui::IsItemHovered();
                    const ImVec2 closeMin(closePos.x, closePos.y);
                    const ImVec2 closeMax(closePos.x + closeSize.x, closePos.y + closeSize.y);
                    dl->AddRectFilled(closeMin, closeMax, closeHovered ? IM_COL32(112, 31, 35, 235) : IM_COL32(28, 28, 32, 220), 6.0f * g_scale);
                    AddTextShadowed(dl, bodyFont, bodySize,
                                    ImVec2(closePos.x + (closeSize.x - ImGui::CalcTextSize("X").x) * 0.5f,
                                           closePos.y + (closeSize.y - ImGui::GetTextLineHeight()) * 0.5f),
                                    ImGui::ColorConvertFloat4ToU32(kText), "X");
                    if (closeClicked)
                    {
                        if (nav.kind == NavTargetKind::CraftRoute) CraftRoute::Stop();
                        if (nav.kind == NavTargetKind::ChainRoute) StopChainRoute();
                        MapPins::FollowPin(0);
                        Checklist::SetTrackedKey(0);
                        events::ClearWorldMapDestination();
                    }
                }
            }
            ImGui::End();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar(3);
            return true;
        }

        const bool ptLang = (lang.rfind("pt", 0) == 0);
        if (disp.x < 520.0f) return false;

        const ImVec2 csz = ComputeCompassSize(disp);
        const float w = csz.x;
        const float h = csz.y;
        const ImVec2 p0 = ComputeCompassPos(opt, disp, w, h, 54.0f * g_scale);
        const ImVec2 p1(p0.x + w, p0.y + h);

        ImGui::SetNextWindowPos(p0, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
        ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav;
        if (!interactive) flags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f * g_scale);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f * g_scale);
        ImGui::PushStyleColor(ImGuiCol_Border, ml::ui::Tokens::kHairlineHi);
        ImGui::SetNextWindowBgAlpha(0.88f);
        if (ImGui::Begin("##ml_top_compass", nullptr, flags))
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float padX = 16.0f * g_scale;
            const float midX = p0.x + w * 0.5f;
            const float tapeHalfW = (w * 0.5f) - padX;
            const float tapeY = p0.y + h * 0.44f;
            float refYaw = 0.0f;
            GetActiveHeadingYaw(ls, &refYaw);
            constexpr float kHalfFov = 1.57079632679f; // +/- 90 deg

            // Dark-fantasy obsidian gradient + champagne end hairlines
            dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kObsidianBg), 8.0f * g_scale);
            dl->AddLine(ImVec2(p0.x + padX, tapeY), ImVec2(p1.x - padX, tapeY),
                        ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kHairline), 1.2f * g_scale);
            // Center reticle diamond
            dl->AddTriangleFilled(ImVec2(midX, p0.y + 2.0f * g_scale),
                                  ImVec2(midX - 4.0f * g_scale, p0.y + 8.0f * g_scale),
                                  ImVec2(midX + 4.0f * g_scale, p0.y + 8.0f * g_scale),
                                  ImGui::ColorConvertFloat4ToU32(kGold));

            dl->PushClipRect(ImVec2(p0.x + 6.0f * g_scale, p0.y), ImVec2(p1.x - 6.0f * g_scale, p1.y), true);

            struct CardSpan { float x0, x1; };
            CardSpan cardSpans[8]{};
            int cardSpanCount = 0;
            auto overlapsCardinal = [&](float lx0, float lx1) -> bool {
                for (int ci = 0; ci < cardSpanCount; ++ci)
                {
                    if (lx0 < cardSpans[ci].x1 && lx1 > cardSpans[ci].x0)
                        return true;
                }
                return false;
            };

            // 15-degree tick marks and 8 cardinal directions (N/S/L/O)
            for (int deg = 0; deg < 360; deg += 15)
            {
                const float rad = static_cast<float>(deg) * 0.0174532925f;
                const float d = WrapAnglePi(rad - refYaw);
                if (std::fabs(d) > kHalfFov + 0.05f) continue;
                const float sx = midX + (d / kHalfFov) * tapeHalfW;
                const bool isMainCard = (deg % 90) == 0;
                const bool isInterCard = (deg % 45) == 0;
                const float tickH = isMainCard ? 7.0f * g_scale : (isInterCard ? 5.0f * g_scale : 3.0f * g_scale);
                dl->AddLine(ImVec2(sx, tapeY - tickH * 0.5f), ImVec2(sx, tapeY + tickH * 0.5f),
                            isMainCard ? ImGui::ColorConvertFloat4ToU32(kGold) : IM_COL32(154, 150, 142, 165),
                            (isMainCard ? 1.5f : 1.2f) * g_scale);
                if (isInterCard)
                {
                    const char* lbl = RadarCardinalLabel(deg / 45, ptLang);
                    const ImVec2 tsz = ImGui::CalcTextSize(lbl);
                    const ImU32 col = (deg == 0)
                        ? IM_COL32(240, 100, 100, 255)
                        : (isMainCard ? ImGui::ColorConvertFloat4ToU32(kGold) : ImGui::ColorConvertFloat4ToU32(kMuted));
                    const float lblX = sx - tsz.x * 0.5f;
                    AddTextShadowed(dl, nullptr, 0.0f, ImVec2(lblX, p0.y + 3.0f * g_scale), col, lbl);
                    if (cardSpanCount < 8)
                        cardSpans[cardSpanCount++] = { lblX - 2.0f * g_scale, lblX + tsz.x + 2.0f * g_scale };
                }
            }

            // Project spatial radar markers + route target onto compass tape
            ImFont* smFont = g_fontSmall ? g_fontSmall : ImGui::GetFont();
            const float smSize = smFont->FontSize;
            const RadarCache::RadarMarker* hoverM = nullptr;
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            bool navPlotted = false;
            int shownCount = 0;
            for (const RadarCache::RadarMarker& m : markers)
            {
                const bool priority = m.isRouteTarget || m.isFollowed || m.isGoalNeed;
                if (!priority && shownCount >= 18) continue;
                if (m.isRouteTarget || m.isFollowed) navPlotted = true;

                const float bearing = std::atan2(m.dx, m.dz);
                const float rel = WrapAnglePi(bearing - refYaw);
                const bool clamped = std::fabs(rel) > kHalfFov;
                if (clamped && !priority) continue;

                const float clampedRel = std::clamp(rel, -kHalfFov, kHalfFov);
                const float sx = midX + (clampedRel / kHalfFov) * tapeHalfW;
                const float sy = p0.y + h * 0.68f;
                const ImU32 accent = RadarMarkerAccent(m);

                if (m.isGoalNeed)
                    dl->AddQuad(ImVec2(sx, sy - 6.5f * g_scale), ImVec2(sx + 6.5f * g_scale, sy),
                                ImVec2(sx, sy + 6.5f * g_scale), ImVec2(sx - 6.5f * g_scale, sy),
                                ImGui::ColorConvertFloat4ToU32(kGold), 1.4f * g_scale);

                if (m.isRouteTarget || m.isFollowed)
                {
                    dl->AddCircleFilled(ImVec2(sx, sy), 5.2f * g_scale, accent, 16);
                    dl->AddCircle(ImVec2(sx, sy), 7.2f * g_scale, ImGui::ColorConvertFloat4ToU32(kGold), 16, 1.5f * g_scale);
                }
                else if (m.isChest)
                {
                    const float r = 4.2f * g_scale;
                    dl->AddRectFilled(ImVec2(sx - r, sy - r), ImVec2(sx + r, sy + r), accent, 1.5f * g_scale);
                    dl->AddRect(ImVec2(sx - r, sy - r), ImVec2(sx + r, sy + r), IM_COL32(10, 12, 15, 230), 1.5f * g_scale, 0, 1.2f * g_scale);
                }
                else
                {
                    dl->AddCircleFilled(ImVec2(sx, sy), 3.8f * g_scale, accent, 12);
                    dl->AddCircle(ImVec2(sx, sy), 3.8f * g_scale, IM_COL32(10, 12, 15, 220), 12, 1.2f * g_scale);
                }

                if (priority || shownCount < 3)
                {
                    char dBuf[20];
                    snprintf(dBuf, sizeof dBuf, "%.0fm", m.dist);
                    const ImVec2 dsz = smFont->CalcTextSizeA(smSize, FLT_MAX, 0.0f, dBuf);
                    const float dx0 = sx + 7.0f * g_scale;
                    if (!overlapsCardinal(dx0, dx0 + dsz.x))
                        AddTextShadowed(dl, smFont, smSize, ImVec2(dx0, sy - dsz.y * 0.5f), accent, dBuf);
                }

                if (interactive && std::fabs(mouse.x - sx) <= 8.0f * g_scale && std::fabs(mouse.y - sy) <= 8.0f * g_scale)
                    hoverM = &m;
                ++shownCount;
            }
            if (!navPlotted && nav.active && nav.hasCoords && ls.hasPos)
            {
                const float ndx = nav.x - ls.playerX;
                const float ndz = nav.z - ls.playerZ;
                const float ndist = std::hypot(ndx, ndz);
                const float bearing = std::atan2(ndx, ndz);
                const float rel = std::clamp(WrapAnglePi(bearing - refYaw), -kHalfFov, kHalfFov);
                const float sx = midX + (rel / kHalfFov) * tapeHalfW;
                const float sy = p0.y + h * 0.68f;
                const ImU32 accent = ImGui::ColorConvertFloat4ToU32(nav.kind == NavTargetKind::CraftRoute ? kCrimsonHi : kGold);
                dl->AddCircleFilled(ImVec2(sx, sy), 5.2f * g_scale, accent, 16);
                dl->AddCircle(ImVec2(sx, sy), 7.2f * g_scale, ImGui::ColorConvertFloat4ToU32(kGold), 16, 1.5f * g_scale);
                char dBuf[20];
                snprintf(dBuf, sizeof dBuf, "%.0fm", ndist);
                const ImVec2 dsz = smFont->CalcTextSizeA(smSize, FLT_MAX, 0.0f, dBuf);
                const float dx0 = sx + 7.0f * g_scale;
                if (!overlapsCardinal(dx0, dx0 + dsz.x))
                    AddTextShadowed(dl, smFont, smSize, ImVec2(dx0, sy - dsz.y * 0.5f), accent, dBuf);
            }
            dl->PopClipRect();

            if (hoverM)
                ImGui::SetTooltip("%s (%.0fm)", hoverM->name[0] ? hoverM->name : TR(MapPins::KindName(hoverM->kind)), hoverM->dist);

            // Subtle active destination sub-pill directly below the compass tape
            if (nav.active)
            {
                char sub[160];
                const bool hasDist = nav.hasCoords && ls.hasPos;
                const float dist = hasDist ? std::hypot(nav.x - ls.playerX, nav.z - ls.playerZ) : 0.0f;
                char dTxt[32];
                FormatDist(dist, dTxt, sizeof dTxt);
                if (nav.kind == NavTargetKind::ChainRoute)
                {
                    if (hasDist)
                        snprintf(sub, sizeof sub, "%s %zu/%zu: %s  \xC2\xB7  %s",
                                 TR("Route"), nav.routeIndex, nav.routeTotal, nav.label.c_str(), dTxt);
                    else
                        snprintf(sub, sizeof sub, "%s %zu/%zu: %s",
                                 TR("Route"), nav.routeIndex, nav.routeTotal, nav.label.c_str());
                }
                else
                {
                    const char* pfx = (nav.kind == NavTargetKind::CraftRoute) ? TR("Auto-GPS") : TR("Target");
                    if (hasDist)
                        snprintf(sub, sizeof sub, "%s: %s  \xC2\xB7  %s", pfx, nav.label.c_str(), dTxt);
                    else
                        snprintf(sub, sizeof sub, "%s: %s", pfx, nav.label.c_str());
                }
                ImDrawList* fdl = ImGui::GetForegroundDrawList();
                ImFont* subFont = ImGui::GetFont();
                const float subSize = ImGui::GetFontSize();
                const float subPadX = 10.0f * g_scale;
                const float maxSubW = std::max(40.0f * g_scale, w - subPadX * 2.0f);
                char subFit[220];
                FitCardLabelBuf(subFont, subSize, sub, maxSubW, subFit, sizeof subFit);
                const ImVec2 ssz = subFont->CalcTextSizeA(subSize, FLT_MAX, 0.0f, subFit);
                const float pw = std::min(w, ssz.x + subPadX * 2.0f);
                const float ph = ssz.y + 6.0f * g_scale;
                const ImVec2 sp0(midX - pw * 0.5f, p1.y + 3.0f * g_scale);
                const ImVec2 sp1(sp0.x + pw, sp0.y + ph);
                fdl->AddRectFilled(sp0, sp1, IM_COL32(14, 16, 20, 232), 5.0f * g_scale);
                fdl->AddRect(sp0, sp1, nav.kind == NavTargetKind::CraftRoute ? ImGui::ColorConvertFloat4ToU32(kCrimsonHi) : ImGui::ColorConvertFloat4ToU32(kGold), 5.0f * g_scale, 0, 1.0f * g_scale);
                AddTextShadowed(fdl, subFont, subSize, ImVec2(sp0.x + subPadX, sp0.y + 3.0f * g_scale),
                                ImGui::ColorConvertFloat4ToU32(kText), subFit);
            }
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);
        return nav.active;
    }

    static void DrawTacticalRadarWindow(RadarOptions opt, const loot::Status& ls,
                                        const std::vector<RadarCache::RadarMarker>& markers,
                                        const std::string& lang)
    {
        if (!opt.radarHud) return;
        if (!IsPlayableSessionStatus(ls)) return;
        const State& st = State::Get();
        if (st.menuOpen && !st.menuWatch) return;
        if (IsGameUiBlockingHud(st)) return;

        const bool ptLang = (lang.rfind("pt", 0) == 0);
        const bool interactive = st.Captures();
        const float sizePx = std::clamp(opt.hudSize, 160.0f, 360.0f) * g_scale;
        const float hdrH = 22.0f * g_scale;
        const float ftrH = 28.0f * g_scale;
        const float winW = sizePx + 14.0f * g_scale;
        const float winH = sizePx + hdrH + ftrH + 8.0f * g_scale;

        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        const int corner = std::clamp(opt.radarCorner, 0, 3);
        const bool right  = (corner == 1 || corner == 3);
        const bool bottom = (corner == 2 || corner == 3);
        const float offX = std::clamp(opt.radarOffsetX, 0.0f, 1200.0f) * g_scale;
        const float offY = std::clamp(opt.radarOffsetY, 0.0f, 1200.0f) * g_scale;
        const float maxX = std::max(0.0f, disp.x - winW);
        const float maxY = std::max(0.0f, disp.y - winH);
        const ImVec2 targetPos(
            std::clamp(right  ? (disp.x - winW - offX) : offX, 0.0f, maxX),
            std::clamp(bottom ? (disp.y - winH - offY) : offY, 0.0f, maxY));

        static int   s_lastRadCorner = -1;
        static float s_lastRadOffX   = -1.0f;
        static float s_lastRadOffY   = -1.0f;
        const bool optPosChanged = (s_lastRadCorner != corner ||
                                    s_lastRadOffX   != opt.radarOffsetX ||
                                    s_lastRadOffY   != opt.radarOffsetY);
        s_lastRadCorner = corner;
        s_lastRadOffX   = opt.radarOffsetX;
        s_lastRadOffY   = opt.radarOffsetY;

        ImGui::SetNextWindowPos(targetPos, (!interactive || optPosChanged) ? ImGuiCond_Always : ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);

        ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav;
        if (!interactive) flags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoMove;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f * g_scale);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(7.0f * g_scale, 5.0f * g_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f * g_scale);
        ImGui::PushStyleColor(ImGuiCol_Border, ml::ui::Tokens::kHairlineHi);
        ImGui::SetNextWindowBgAlpha(0.90f);
        if (ImGui::Begin("##ml_tactical_radar", nullptr, flags))
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 wp = ImGui::GetWindowPos();
            if (interactive && !optPosChanged && !ImGui::IsMouseDown(0) &&
                (std::fabs(wp.x - targetPos.x) > 1.5f || std::fabs(wp.y - targetPos.y) > 1.5f))
            {
                const float invScale = (g_scale > 0.01f) ? (1.0f / g_scale) : 1.0f;
                const float newOffX = std::clamp((right  ? (disp.x - winW - wp.x) : wp.x) * invScale, 0.0f, 1200.0f);
                const float newOffY = std::clamp((bottom ? (disp.y - winH - wp.y) : wp.y) * invScale, 0.0f, 1200.0f);
                RadarOptions updated = opt;
                updated.radarOffsetX = newOffX;
                updated.radarOffsetY = newOffY;
                s_lastRadOffX = newOffX;
                s_lastRadOffY = newOffY;
                MapPins::SetOptions(updated);
            }
            const float range = std::clamp(opt.hudRange, 15.0f, 200.0f);
            const float radiusPx = sizePx * 0.46f;
            const ImVec2 center(wp.x + winW * 0.5f, wp.y + hdrH + sizePx * 0.5f);

            // Header bar: mode + range using g_fontSmall + FitCardLabel
            ImFont* smFont = g_fontSmall ? g_fontSmall : ImGui::GetFont();
            const float smSize = smFont->FontSize;
            char rngBuf[24];
            snprintf(rngBuf, sizeof rngBuf, "%.0fm", range);
            const ImVec2 rsz = smFont->CalcTextSizeA(smSize, FLT_MAX, 0.0f, rngBuf);
            const float hdrMaxW = std::max(24.0f * g_scale, winW - rsz.x - 20.0f * g_scale);
            char hdrTitle[128];
            FitCardLabelBuf(smFont, smSize, opt.radarRotateWithPlayer ? TR("Radar (Yaw)") : TR("Radar (North)"), hdrMaxW, hdrTitle, sizeof hdrTitle);
            const float hdrY = wp.y + (hdrH - smSize) * 0.5f;
            AddTextShadowed(dl, smFont, smSize, ImVec2(wp.x + 8.0f * g_scale, hdrY),
                            ImGui::ColorConvertFloat4ToU32(kGold), hdrTitle);
            AddTextShadowed(dl, smFont, smSize, ImVec2(wp.x + winW - rsz.x - 8.0f * g_scale, hdrY),
                            ImGui::ColorConvertFloat4ToU32(kTextDim), rngBuf);

            // Obsidian circular radar plate + concentric rings
            dl->AddCircleFilled(center, radiusPx + 4.0f * g_scale, IM_COL32(10, 12, 15, 242), 48);
            dl->AddCircle(center, radiusPx + 4.0f * g_scale, ImGui::ColorConvertFloat4ToU32(kGoldDim), 48, 1.4f * g_scale);
            dl->AddCircle(center, radiusPx, ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kHairlineHi), 48, 1.0f * g_scale);
            dl->AddCircle(center, radiusPx * 0.5f, IM_COL32(196, 173, 132, 40), 36, 1.0f * g_scale);

            float rotYaw = 0.0f;
            if (opt.radarRotateWithPlayer) GetActiveHeadingYaw(ls, &rotYaw);
            const float sn = std::sin(rotYaw);
            const float cs = std::cos(rotYaw);

            // Rotated crosshairs and N/S/L/O cardinal markers on the rim
            for (int c = 0; c < 4; ++c)
            {
                const float angle = static_cast<float>(c) * 1.57079632679f; // 0=N, 1=E/L, 2=S, 3=W/O
                const float wx = std::sin(angle), wz = std::cos(angle);
                const float rx =  wx * cs - wz * sn;
                const float rf =  wx * sn + wz * cs;
                const ImVec2 rimPt(center.x + rx * radiusPx, center.y - rf * radiusPx);
                dl->AddLine(center, rimPt, IM_COL32(196, 173, 132, 36), 1.0f * g_scale);
                const char* lbl = RadarCardinalLabel(c * 2, ptLang);
                const ImVec2 lsz = ImGui::CalcTextSize(lbl);
                const ImVec2 txtPt(center.x + rx * (radiusPx - 8.0f * g_scale) - lsz.x * 0.5f,
                                   center.y - rf * (radiusPx - 8.0f * g_scale) - lsz.y * 0.5f);
                AddTextShadowed(dl, nullptr, 0.0f, txtPt,
                                c == 0 ? IM_COL32(240, 100, 100, 255) : ImGui::ColorConvertFloat4ToU32(kGold), lbl);
            }

            // Plot combined spatial snapshot markers
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            const RadarCache::RadarMarker* hoverM = nullptr;
            float hoverD2 = 100.0f * g_scale * g_scale;
            const float pxPerM = radiusPx / range;

            for (const RadarCache::RadarMarker& m : markers)
            {
                const bool pinPriority = m.isRouteTarget || m.isFollowed;
                if (!pinPriority && m.dist > range) continue;

                const float lr = m.dx * cs - m.dz * sn;
                const float lf = m.dx * sn + m.dz * cs;
                float mx = lr * pxPerM;
                float my = -lf * pxPerM;
                const float len = std::hypot(mx, my);
                const bool clamped = len > radiusPx - 3.0f * g_scale;
                if (clamped)
                {
                    if (!pinPriority) continue;
                    const float inv = (radiusPx - 3.0f * g_scale) / std::max(0.001f, len);
                    mx *= inv;
                    my *= inv;
                }

                const ImVec2 pt(center.x + mx, center.y + my);
                const ImU32 accent = RadarMarkerAccent(m);

                if (pinPriority)
                    DrawDottedLine(dl, center, pt, accent, 6.0f * g_scale);

                if (m.isGoalNeed)
                    dl->AddCircle(pt, 6.4f * g_scale, ImGui::ColorConvertFloat4ToU32(kGold), 16, 1.4f * g_scale);

                if (m.isRouteTarget || m.isFollowed)
                {
                    dl->AddCircleFilled(pt, 4.8f * g_scale, accent, 16);
                    dl->AddCircle(pt, 6.8f * g_scale, ImGui::ColorConvertFloat4ToU32(kGold), 16, 1.5f * g_scale);
                }
                else if (m.isChest)
                {
                    const float r = 3.8f * g_scale;
                    dl->AddRectFilled(ImVec2(pt.x - r, pt.y - r), ImVec2(pt.x + r, pt.y + r), accent, 1.5f * g_scale);
                    dl->AddRect(ImVec2(pt.x - r, pt.y - r), ImVec2(pt.x + r, pt.y + r), IM_COL32(10, 12, 15, 220), 1.5f * g_scale, 0, 1.0f * g_scale);
                }
                else if (m.kind == PinKind::Creature)
                {
                    const float r = 4.0f * g_scale;
                    dl->AddTriangleFilled(ImVec2(pt.x, pt.y - r), ImVec2(pt.x - r, pt.y + r * 0.8f),
                                          ImVec2(pt.x + r, pt.y + r * 0.8f), accent);
                }
                else
                {
                    dl->AddCircleFilled(pt, 3.4f * g_scale, accent, 12);
                    dl->AddCircle(pt, 3.4f * g_scale, IM_COL32(10, 12, 15, 210), 12, 0.9f * g_scale);
                }

                if (interactive)
                {
                    const float md2 = (mouse.x - pt.x) * (mouse.x - pt.x) + (mouse.y - pt.y) * (mouse.y - pt.y);
                    if (md2 <= hoverD2) { hoverD2 = md2; hoverM = &m; }
                }
            }

            // Player directional chevron at center
            const float arrowYaw = (opt.radarRotateWithPlayer || !ls.hasYaw) ? 0.0f : ls.playerYaw;
            const float asn = std::sin(arrowYaw), acs = std::cos(arrowYaw);
            auto rotArrow = [&](float lx, float ly) -> ImVec2 {
                return ImVec2(center.x + (lx * acs - ly * asn) * g_scale,
                              center.y + (lx * asn + ly * acs) * g_scale);
            };
            const ImVec2 pTri[3] = { rotArrow(0.0f, -6.5f), rotArrow(-4.8f, 4.8f), rotArrow(4.8f, 4.8f) };
            dl->AddTriangleFilled(pTri[0], pTri[1], pTri[2], ImGui::ColorConvertFloat4ToU32(kGold));
            dl->AddTriangle(pTri[0], pTri[1], pTri[2], IM_COL32(14, 16, 20, 240), 1.0f * g_scale);

            if (hoverM)
                ImGui::SetTooltip("%s (%.0fm)", hoverM->name[0] ? hoverM->name : TR(MapPins::KindName(hoverM->kind)), hoverM->dist);

            // Footer: interactive quick buttons or marker count summary using g_fontSmall + FitCardLabel
            if (g_fontSmall) ImGui::PushFont(g_fontSmall);
            const float ftrPadY = std::max(2.0f * g_scale, (ftrH - (smSize + ImGui::GetStyle().FramePadding.y * 2.0f)) * 0.5f);
            ImGui::SetCursorScreenPos(ImVec2(wp.x + 8.0f * g_scale, wp.y + hdrH + sizePx + ftrPadY));
            if (interactive)
            {
                auto stripId = [](const char* s) -> std::string {
                    const char* id = std::strstr(s, "##");
                    return id ? std::string(s, id) : std::string(s);
                };
                const std::string modeVis = stripId(opt.radarRotateWithPlayer ? TR("Yaw##rad") : TR("North##rad"));
                const std::string markVis = stripId(TR("Mark Chest##rad"));
                const float btnPad = ImGui::GetStyle().FramePadding.x * 2.0f;
                const float btnGap = 6.0f * g_scale;
                const float availW = std::max(40.0f * g_scale, winW - 16.0f * g_scale);
                const float modeNat = smFont->CalcTextSizeA(smSize, FLT_MAX, 0.0f, modeVis.c_str()).x + btnPad;
                const float markNat = smFont->CalcTextSizeA(smSize, FLT_MAX, 0.0f, markVis.c_str()).x + btnPad;
                float modeMaxBox = modeNat;
                float markMaxBox = markNat;
                if (modeNat + btnGap + markNat > availW)
                {
                    modeMaxBox = std::min(modeNat, (availW - btnGap) * 0.42f);
                    markMaxBox = std::max(24.0f * g_scale, availW - btnGap - modeMaxBox);
                }
                char modeFit[96], markFit[96], modeBtn[112], markBtn[112];
                FitCardLabelBuf(smFont, smSize, modeVis.c_str(), std::max(10.0f * g_scale, modeMaxBox - btnPad), modeFit, sizeof modeFit);
                FitCardLabelBuf(smFont, smSize, markVis.c_str(), std::max(10.0f * g_scale, markMaxBox - btnPad), markFit, sizeof markFit);
                snprintf(modeBtn, sizeof modeBtn, "%s##rad_mode", modeFit);
                snprintf(markBtn, sizeof markBtn, "%s##rad_mark", markFit);

                bool optChanged = false;
                if (ImGui::SmallButton(modeBtn))
                {
                    opt.radarRotateWithPlayer = !opt.radarRotateWithPlayer;
                    optChanged = true;
                }
                ImGui::SameLine(0.0f, btnGap);
                if (ImGui::SmallButton(markBtn))
                    MarkNearestChestOpened();
                if (optChanged) MapPins::SetOptions(opt);
            }
            else
            {
                char ftrBuf[64], ftrFit[96];
                snprintf(ftrBuf, sizeof ftrBuf, "%d %s", static_cast<int>(markers.size()), TR("markers"));
                FitCardLabelBuf(smFont, smSize, ftrBuf, winW - 16.0f * g_scale, ftrFit, sizeof ftrFit);
                AddTextShadowed(dl, smFont, smSize,
                                ImVec2(wp.x + 8.0f * g_scale, wp.y + hdrH + sizePx + (ftrH - smSize) * 0.5f),
                                ImGui::ColorConvertFloat4ToU32(kMuted), ftrFit);
            }
            if (g_fontSmall) ImGui::PopFont();
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);
    }

    static void DrawGoalsHud(const RadarOptions& opt)
    {
        EnsureWishlistLoaded();
        if (!s_goalsHudVisible || s_wishlistGoals.empty()) return;
        if (!IsGameplayHudActive()) return;
        const State& st = State::Get();
        // Do not cover the full menu when Goals view itself is open
        if (st.menuOpen && !st.menuWatch && s_ccNav == CcNavMode::Wishlist) return;

        // Cached goal material aggregation & throttled (250ms) live counts so Present() has zero per-frame allocations/locks.
        struct HudRow { GoalAggMat mat; long long have; float nearDist; bool ready; };
        static std::vector<GoalAggMat> s_hudMats;
        static uint64_t                s_hudMatVer = 0;
        static std::vector<HudRow>     s_hudRows;
        static int                     s_hudReadyCnt = 0;
        static uint64_t                s_hudSnapGoalVer = 0;
        static uint64_t                s_hudSnapChkVer  = UINT64_MAX;
        static ULONGLONG               s_hudLastSampleAt = 0;

        if (s_hudMatVer != s_wishlistVersion)
        {
            s_hudMats = ComputeGoalMaterials();
            s_hudMatVer = s_wishlistVersion;
        }
        if (s_hudMats.empty()) return;

        const uint64_t chkVer = Checklist::Version();
        const ULONGLONG nowHud = GetTickCount64();
        if (s_hudSnapGoalVer != s_wishlistVersion || s_hudSnapChkVer != chkVer || (nowHud - s_hudLastSampleAt) >= 250)
        {
            s_hudSnapGoalVer  = s_wishlistVersion;
            s_hudSnapChkVer   = chkVer;
            s_hudLastSampleAt = nowHud;

            const loot::Status s = loot::GetStatus();
            static loot::Nearby s_hudNear[loot::kNearbyRows];
            const int nearN = (s.started && s.actorManager) ? loot::CopyNearby(s_hudNear, loot::kNearbyRows) : 0;
            auto findNearMatDist = [&](const GoalAggMat& am) -> float {
                for (int i = 0; i < nearN; ++i)
                {
                    if (am.key && s_hudNear[i].itemKey == am.key) return s_hudNear[i].dist;
                    if (!am.tagSpec.empty() && s_hudNear[i].itemKey)
                    {
                        if (const Item* ni = ItemDb::Find(s_hudNear[i].itemKey))
                        {
                            size_t p = 0;
                            while (p < am.tagSpec.size())
                            {
                                while (p < am.tagSpec.size() && am.tagSpec[p] == ' ') ++p;
                                size_t e = am.tagSpec.find(' ', p);
                                if (e == std::string::npos) e = am.tagSpec.size();
                                if (e > p && ni->HasTag(am.tagSpec.substr(p, e - p))) return s_hudNear[i].dist;
                                p = e;
                            }
                        }
                    }
                }
                return -1.0f;
            };

            s_hudRows.clear();
            s_hudRows.reserve(s_hudMats.size());
            s_hudReadyCnt = 0;
            for (const GoalAggMat& am : s_hudMats)
            {
                const long long have = OwnedIngredientCount(am.key, am.tagSpec);
                const bool rdy = (am.key || !am.tagSpec.empty()) && (have >= am.need);
                if (rdy) ++s_hudReadyCnt;
                s_hudRows.push_back({ am, have, (!rdy) ? findNearMatDist(am) : -1.0f, rdy });
            }
            std::stable_sort(s_hudRows.begin(), s_hudRows.end(), [](const HudRow& a, const HudRow& b) {
                if (a.ready != b.ready) return !a.ready;
                const bool an = (a.nearDist >= 0.0f), bn = (b.nearDist >= 0.0f);
                if (an != bn) return an;
                return false;
            });
        }

        const std::vector<HudRow>& rows = s_hudRows;
        if (rows.empty()) return;

        const size_t shown = std::min<size_t>(6, rows.size());
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        const float w = 310.0f * g_scale;
        const float rowH = 30.0f * g_scale;
        const float h = 40.0f * g_scale + static_cast<float>(shown) * rowH + (rows.size() > shown ? 20.0f * g_scale : 6.0f * g_scale);
        const float topY = (opt.toastCorner == 1) ? 112.0f * g_scale : 22.0f * g_scale;
        const bool interactive = st.Captures();

        ImGui::SetNextWindowPos(ImVec2(disp.x - w - 22.0f * g_scale, topY), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
        ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav;
        if (!interactive) flags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f * g_scale);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f * g_scale);
        ImGui::PushStyleColor(ImGuiCol_Border, kBronze);
        ImGui::SetNextWindowBgAlpha(0.90f);
        if (ImGui::Begin("##ml_goals_hud", nullptr, flags))
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 wp = ImGui::GetWindowPos();
            const float hdrH = 30.0f * g_scale;
            dl->AddRectFilled(wp, ImVec2(wp.x + w, wp.y + hdrH), IM_COL32(92, 14, 18, 220), 10.0f * g_scale, ImDrawFlags_RoundCornersTop);
            char hdr[64];
            snprintf(hdr, sizeof hdr, "%s (%d)  \xC2\xB7  %d/%d", TR("Goals"),
                     static_cast<int>(s_wishlistGoals.size()), s_hudReadyCnt, static_cast<int>(s_hudMats.size()));
            ImFont* bodyFont = ImGui::GetFont();
            const float bodySize = ImGui::GetFontSize();
            const float hdrMaxW = interactive ? (w - 42.0f * g_scale) : (w - 16.0f * g_scale);
            char hdrFit[160];
            FitCardLabelBuf(bodyFont, bodySize, hdr, hdrMaxW, hdrFit, sizeof hdrFit);
            AddTextShadowed(dl, bodyFont, bodySize, ImVec2(wp.x + 8.0f * g_scale, wp.y + (hdrH - bodySize) * 0.5f),
                            ImGui::ColorConvertFloat4ToU32(kGold), hdrFit);
            if (interactive)
            {
                ImGui::SetCursorScreenPos(ImVec2(wp.x + w - 28.0f * g_scale, wp.y + 4.0f * g_scale));
                if (ImGui::SmallButton("X##ghud_close")) { s_goalsHudVisible = false; SaveWishlist(); }
            }

            ImFont* smFont = g_fontSmall ? g_fontSmall : bodyFont;
            const float smSize = smFont->FontSize;
            const ImU32 kReadyMint = IM_COL32(158, 230, 184, 255); // #9EE6B8
            const float rowsTopY = wp.y + hdrH + 5.0f * g_scale;
            for (size_t ri = 0; ri < shown; ++ri)
            {
                const HudRow& hr = rows[ri];
                const bool isNear = (hr.nearDist >= 0.0f);
                const ImVec2 r0(wp.x + 8.0f * g_scale, rowsTopY + static_cast<float>(ri) * rowH);
                const ImVec2 r1(r0.x + w - 16.0f * g_scale, r0.y + rowH - 3.0f * g_scale);
                const float frac = hr.mat.need > 0 ? std::clamp(static_cast<float>(hr.have) / static_cast<float>(hr.mat.need), 0.0f, 1.0f) : 0.0f;
                dl->AddRectFilled(r0, r1, IM_COL32(20, 19, 24, 225), 4.0f * g_scale);
                if (frac > 0.0f)
                {
                    dl->AddRectFilled(r0, ImVec2(r0.x + (r1.x - r0.x) * frac, r1.y),
                                      hr.ready ? IM_COL32(34, 92, 54, 155) : IM_COL32(128, 28, 30, 125), 4.0f * g_scale);
                }
                dl->AddRect(r0, r1, hr.ready ? IM_COL32(82, 206, 128, 195) : (isNear ? ImGui::ColorConvertFloat4ToU32(kGold) : IM_COL32(198, 56, 56, 180)),
                            4.0f * g_scale, 0, 1.0f * g_scale);
                char cnt[48];
                if (isNear) snprintf(cnt, sizeof cnt, "%lld/%d \xC2\xB7 %.0fm!", hr.have, hr.mat.need, hr.nearDist);
                else        snprintf(cnt, sizeof cnt, "%lld/%d", hr.have, hr.mat.need);
                const ImVec2 cs = smFont->CalcTextSizeA(smSize, FLT_MAX, 0.0f, cnt);
                const float nameX = r0.x + 6.0f * g_scale;
                const float nameMaxX = std::max(nameX + 24.0f * g_scale, r1.x - cs.x - 10.0f * g_scale);
                char matFit[256];
                FitCardLabelBuf(smFont, smSize, hr.mat.name.c_str(), nameMaxX - nameX, matFit, sizeof matFit);
                const float textY = r0.y + ((r1.y - r0.y) - smSize) * 0.5f;

                dl->PushClipRect(ImVec2(nameX, r0.y), ImVec2(nameMaxX, r1.y), true);
                AddTextShadowed(dl, smFont, smSize, ImVec2(nameX, textY),
                                hr.ready ? kReadyMint : ImGui::ColorConvertFloat4ToU32(kText), matFit);
                dl->PopClipRect();
                AddTextShadowed(dl, smFont, smSize, ImVec2(r1.x - cs.x - 6.0f * g_scale, textY),
                                isNear ? ImGui::ColorConvertFloat4ToU32(kGold) : (hr.ready ? kReadyMint : IM_COL32(242, 143, 143, 255)), cnt);
            }
            if (rows.size() > shown)
            {
                char moreBuf[32], moreFit[64];
                snprintf(moreBuf, sizeof moreBuf, "+%d %s", static_cast<int>(rows.size() - shown), TR("more"));
                FitCardLabelBuf(smFont, smSize, moreBuf, w - 16.0f * g_scale, moreFit, sizeof moreFit);
                AddTextShadowed(dl, smFont, smSize, ImVec2(wp.x + 10.0f * g_scale, rowsTopY + static_cast<float>(shown) * rowH + 1.0f * g_scale),
                                ImGui::ColorConvertFloat4ToU32(kTextDim), moreFit);
            }
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }

    // Compact borderless dark pill when menu is closed: Auto-Loot ON/PAUSED + bag status
    // (appends active destination only when not already shown by the top compass/banner).
    // Zero per-frame heap allocations; renders strictly on Render Thread.
    static void DrawCompactTrackerHud(const RadarOptions& opt, bool autoLootEnabled,
                                      const ActiveNavigationTarget& nav, bool topDestinationShown)
    {
        if (!opt.trackerHud) return;
        if (!IsGameplayHudActive()) return;
        const State& st = State::Get();
        if (st.menuOpen && !st.menuWatch) return;

        const loot::Status ls = loot::GetStatus();
        const bool activeOk = ls.started && ls.resolved && autoLootEnabled && !ls.settling;
        const char* statusTxt = !autoLootEnabled
            ? TR("Auto-Loot: OFF")
            : (ls.settling ? TR("Auto-Loot: PAUSED") : TR("Auto-Loot: ON"));

        char targetSuffix[160] = "";
        if (nav.active && !topDestinationShown)
        {
            const bool hasDist = nav.hasCoords && ls.hasPos;
            const float dx = hasDist ? (nav.x - ls.playerX) : 0.0f;
            const float dz = hasDist ? (nav.z - ls.playerZ) : 0.0f;
            const float dist = hasDist ? std::sqrt(dx * dx + dz * dz) : 0.0f;
            char dTxt[32];
            FormatDist(dist, dTxt, sizeof dTxt);
            if (nav.kind == NavTargetKind::ChainRoute && hasDist)
                snprintf(targetSuffix, sizeof targetSuffix, "  \xC2\xB7  %s %zu/%zu: %s (%s %s)",
                         TR("Route"), nav.routeIndex, nav.routeTotal, nav.label.c_str(), dTxt, CardinalDir(dx, dz));
            else if (nav.kind == NavTargetKind::CraftRoute && hasDist)
                snprintf(targetSuffix, sizeof targetSuffix, "  \xC2\xB7  %s: %s (%s %s)",
                         TR("Auto-GPS"), nav.label.c_str(), dTxt, CardinalDir(dx, dz));
            else if (hasDist)
                snprintf(targetSuffix, sizeof targetSuffix, "  \xC2\xB7  %s (%s %s)",
                         nav.label.c_str(), dTxt, CardinalDir(dx, dz));
            else
                snprintf(targetSuffix, sizeof targetSuffix, "  \xC2\xB7  %s", nav.label.c_str());
        }

        char bagSuffix[48] = "";
        bool bagWarnAmber = false;
        bool bagWarnCrit  = false;
        if (ls.bagSlots > 0)
        {
            const int pct = (ls.bagUsed * 100) / ls.bagSlots;
            if (ls.bagFull || pct >= 98)
            {
                bagWarnCrit = true;
                snprintf(bagSuffix, sizeof bagSuffix, "  \xC2\xB7  %s (%d/%d)", TR("Bag FULL"), ls.bagUsed, ls.bagSlots);
            }
            else if (pct >= 85)
            {
                bagWarnAmber = true;
                snprintf(bagSuffix, sizeof bagSuffix, "  \xC2\xB7  %s %d%% (%d/%d)", TR("Bag"), pct, ls.bagUsed, ls.bagSlots);
            }
            else
            {
                snprintf(bagSuffix, sizeof bagSuffix, "  \xC2\xB7  %s %d/%d", TR("Bag"), ls.bagUsed, ls.bagSlots);
            }
        }

        ImFont* smFont = g_fontSmall ? g_fontSmall : ImGui::GetFont();
        const float smSize = smFont->FontSize;
        const ImVec2 statusSz = smFont->CalcTextSizeA(smSize, FLT_MAX, 0.0f, statusTxt);
        const ImVec2 bagSz = bagSuffix[0] ? smFont->CalcTextSizeA(smSize, FLT_MAX, 0.0f, bagSuffix) : ImVec2(0.0f, 0.0f);
        const float maxW = 680.0f * g_scale;
        const float maxTextW = maxW - 36.0f * g_scale;
        const float maxTargetW = std::max(0.0f, maxTextW - statusSz.x - bagSz.x);
        char fittedTargetBuf[220];
        const char* fittedTarget = targetSuffix[0]
            ? FitCardLabelBuf(smFont, smSize, targetSuffix, maxTargetW, fittedTargetBuf, sizeof fittedTargetBuf)
            : "";
        const ImVec2 targetSz = fittedTarget[0]
            ? smFont->CalcTextSizeA(smSize, FLT_MAX, 0.0f, fittedTarget)
            : ImVec2(0.0f, 0.0f);

        const float totalTextW = statusSz.x + bagSz.x + targetSz.x;
        const float h = 32.0f * g_scale;
        const float w = std::clamp(totalTextW + 38.0f * g_scale, 140.0f * g_scale, maxW);
        const ImVec2 p0(18.0f * g_scale, 18.0f * g_scale);
        const ImVec2 p1(p0.x + w, p0.y + h);

        ImGui::SetNextWindowPos(p0, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 4.0f * g_scale);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f * g_scale);
        const ImVec4 borderCol = bagWarnCrit
            ? ImVec4(kCrimsonHi.x, kCrimsonHi.y, kCrimsonHi.z, 0.85f)
            : (bagWarnAmber ? ImVec4(ml::ui::Tokens::kAmberWarn.x, ml::ui::Tokens::kAmberWarn.y, ml::ui::Tokens::kAmberWarn.z, 0.78f)
                            : ImVec4(ml::ui::Tokens::kHairline.x, ml::ui::Tokens::kHairline.y, ml::ui::Tokens::kHairline.z, 0.45f));
        ImGui::PushStyleColor(ImGuiCol_Border, borderCol);
        ImGui::SetNextWindowBgAlpha(0.90f);
        if (ImGui::Begin("##ml_compact_hud", nullptr,
                         ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
                         ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing))
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImU32 boltCol = bagWarnCrit
                ? IM_COL32(240, 120, 120, 255)
                : (bagWarnAmber ? ImGui::ColorConvertFloat4ToU32(kWarn)
                                : (activeOk ? ImGui::ColorConvertFloat4ToU32(kGood)
                                            : (ls.settling ? ImGui::ColorConvertFloat4ToU32(kWarn) : ImGui::ColorConvertFloat4ToU32(kMuted))));
            ml::ui::Widgets::DrawVectorBolt(dl, ImVec2(p0.x + 14.0f * g_scale, p0.y + h * 0.5f), 6.5f * g_scale, boltCol);
            dl->PushClipRect(ImVec2(p0.x + 25.0f * g_scale, p0.y), ImVec2(p1.x - 8.0f * g_scale, p1.y), true);
            float tx = p0.x + 26.0f * g_scale;
            const float ty = p0.y + (h - smSize) * 0.5f;
            const ImU32 baseCol = ImGui::ColorConvertFloat4ToU32(bagWarnCrit ? kText : (bagWarnAmber ? kWarn : kText));
            AddTextShadowed(dl, smFont, smSize, ImVec2(tx, ty), baseCol, statusTxt);
            tx += statusSz.x;
            if (bagSuffix[0])
            {
                const ImU32 bagCol = bagWarnCrit
                    ? IM_COL32(240, 120, 120, 255)
                    : (bagWarnAmber ? ImGui::ColorConvertFloat4ToU32(kWarn) : ImGui::ColorConvertFloat4ToU32(kText));
                AddTextShadowed(dl, smFont, smSize, ImVec2(tx, ty), bagCol, bagSuffix);
                tx += bagSz.x;
            }
            if (fittedTarget[0])
                AddTextShadowed(dl, smFont, smSize, ImVec2(tx, ty), ImGui::ColorConvertFloat4ToU32(kText), fittedTarget);
            dl->PopClipRect();
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);
    }

    static void DrawRadarHud(bool autoLootEnabled, const std::string& lang)
    {
        UpdateActiveRoute();
        const RadarOptions opt = MapPins::GetOptions();
        if (opt.autoLootGoals) SyncGoalNeedsIfDirty();
        s_lastToastBR = DrawDiscoveryToast(opt);
        const loot::Status ls = loot::GetStatus();
        if (!IsPlayableSessionStatus(ls)) return;
        const ActiveNavigationTarget nav = GetActiveNavigationTarget(opt, &ls, true);
        DrawGoalsHud(opt);

        static std::vector<RadarCache::RadarMarker> s_radarMarkers;
        if (opt.radarHud || opt.topCompass)
            RefreshCombinedRadarSnapshot(opt, ls, s_radarMarkers);
        const bool topDestShown = DrawTopTacticalCompass(opt, ls, s_radarMarkers, lang, nav);
        DrawCompactTrackerHud(opt, autoLootEnabled, nav, topDestShown);
        if (opt.radarHud) DrawTacticalRadarWindow(opt, ls, s_radarMarkers, lang);
    }

    static void TabNearby()
    {
        const loot::Status s = loot::GetStatus();
        if (!s.started) { ImGui::TextColored(kWarn, TR("Loot engine not started.")); return; }
        if (!s.resolved) { ImGui::TextColored(kWarn, TR("Game functions did not resolve; see Status.")); return; }
        if (!s.actorManager) { ImGui::TextDisabled(TR("Waiting for the world to load.")); return; }
        if (!s.playerFound) { ImGui::TextDisabled(TR("Player not found in the scene yet.")); return; }
        ImGui::Text(TR("%d objects within scan range, %d lootable now."), s.candidates, s.lootable);
        ImGui::SameLine();
        if (s.settling) ImGui::TextColored(kWarn, TR("paused: %s"), s.hold);
        else ImGui::TextDisabled(TR("scan %.1f ms"), s.lastScanMs);
        ImGui::TextDisabled(TR("Objects are listed nearest first, with the rule that decided each one. Empty nodes read as not ready until the game or arming fills them. What you are wearing and carrying is left out."));

        static loot::Nearby rows[loot::kNearbyRows];
        const int n = loot::CopyNearby(rows, loot::kNearbyRows);
        if (s.listed > n) ImGui::TextColored(kWarn, TR("Showing the nearest %d of %d. The rest are further away."), n, s.listed);
        if (ImGui::BeginTable("nearby", 4, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH, ImVec2(0, 300.0f * g_scale)))
        {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn(TR("Distance (m)"), ImGuiTableColumnFlags_WidthFixed, 82 * g_scale);
            ImGui::TableSetupColumn(TR("Object"), ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn(TR("Class"), ImGuiTableColumnFlags_WidthFixed, 130 * g_scale);
            ImGui::TableSetupColumn(TR("Decision"), ImGuiTableColumnFlags_WidthFixed, 300 * g_scale);
            ImGui::TableHeadersRow();
            for (int i = 0; i < n; ++i)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); ImGui::Text("%.1f", rows[i].dist);
                char friendlyName[128] = {};
                const char* rawName = rows[i].name;
                const bool rawPath = rawName[0] == '/' || std::strchr(rawName, '\\') != nullptr;
                if (rawPath)
                {
                    const char* base = rawName + std::strlen(rawName);
                    while (base > rawName && base[-1] != '/' && base[-1] != '\\') --base;
                    snprintf(friendlyName, sizeof friendlyName, "%s", base);
                    for (char* ch = friendlyName; *ch; ++ch) if (*ch == '_' || *ch == '-') *ch = ' ';
                    if (_strnicmp(friendlyName, "gimmick ", 8) == 0)
                        memmove(friendlyName, friendlyName + 8, std::strlen(friendlyName + 8) + 1);
                }
                else if (_stricmp(rawName, "entity") == 0)
                    snprintf(friendlyName, sizeof friendlyName, "%s", TR("Unidentified object"));
                else
                    snprintf(friendlyName, sizeof friendlyName, "%s", TR(rawName));
                ImGui::TableSetColumnIndex(1); ImGui::TextUnformatted(friendlyName);
                if (ImGui::BeginItemTooltip())
                {
                    ImGui::Text(TR("entity %08X"), rows[i].eid);
                    if (rawPath) ImGui::Text(TR("Raw object path: %s"), rawName);
                    // What a rule can be written against, on the row where the
                    // verdict was seen: the class for the Classes tab, the tags
                    // for the Tags tab.
                    if (rows[i].klass[0]) ImGui::Text(TR("class %s"), rows[i].klass);
                    if (rows[i].value >= 0) ImGui::Text(TR("list price %lld copper"), rows[i].value);
                    if (rows[i].tags[0])
                    {
                        ImGui::TextDisabled(TR("tags, any of which can be set to never in the Tags tab:"));
                        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
                        ImGui::TextUnformatted(rows[i].tags);
                        ImGui::PopTextWrapPos();
                    }
                    ImGui::EndTooltip();
                }
                ImGui::TableSetColumnIndex(2); ImGui::TextDisabled("%s", rows[i].klass[0] ? TR(rows[i].klass) : TR("Unknown"));
                ImGui::TableSetColumnIndex(3);
                ImGui::TextColored(rows[i].loot ? kGood : kMuted, "%s", TR(rows[i].verdict));
            }
            ImGui::EndTable();
        }
    }

    // An address and a button that copies it. The overlay cannot show a web
    // page and pulling the player out to a browser mid-game would be worse, so
    // the clipboard is the useful half of a link here.
    static void LinkRow(const char* label, const char* url)
    {
        ImGui::TextDisabled("%s", label);
        s_linkLabel.Next();
        ImGui::TextColored(kGoldDim, "%s", url);
        ImGui::SameLine();
        ImGui::PushID(url);
        if (ImGui::SmallButton(TR("Copy"))) ImGui::SetClipboardText(url);
        if (ImGui::BeginItemTooltip()) { ImGui::TextUnformatted(TR("Copy to the clipboard.")); ImGui::EndTooltip(); }
        ImGui::PopID();
    }

    static void TabStatus()
    {
        const State& st = State::Get();
        const loot::Status s = loot::GetStatus();
        ImGui::Text(TR("CrimsonQoL v%s for game build %s"), ML_VERSION_FULL, ML_GAME_BUILD);
        LinkRow("Mod page", ML_MOD_PAGE);
        LinkRow("Source", ML_SOURCE_URL);
        ImGui::Text(TR("Settings: %ls"), Settings::Path().c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton(TR("Reload now"))) Settings::Load();
        ImGui::SameLine();
        if (ImGui::SmallButton(TR("Save now"))) Settings::Save();
        // Nobody thinks to look in bin64, and the log is the first thing asked
        // for in a report, so the whole path is here with a way to reach it.
        {
            const std::wstring logPath = ml::Log::Path();
            ImGui::Text(TR("Log: %ls"), logPath.c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton(TR("Open folder"))) ShellExecuteW(nullptr, L"open", ml::Log::Dir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            if (ImGui::BeginItemTooltip()) { ImGui::TextUnformatted(TR("Opens the folder in Explorer. The log is rewritten every launch and is what to attach to a report.")); ImGui::EndTooltip(); }
            ImGui::SameLine();
            if (ImGui::SmallButton(TR("Copy path"))) { char buf[512]; snprintf(buf, sizeof buf, "%ls", logPath.c_str()); ImGui::SetClipboardText(buf); }
        }

        Section(TR("Overlay"));
        OnOff("DirectX 12 hooks", st.hooksOk, "installed", "failed");
        {
            Config& c = Settings::Get();
            if (CfgToggle(TR("Wrap the swapchain"), &c.wrapSwapChain,
                          "Takes effect next launch.\n\nOn, the overlay draws under DLSS frame generation, which needs this mod to hand the game a wrapped swapchain.\n\n"
                          "Off, the overlay draws through the present hook instead. Everything looks the same unless frame generation is on, "
                          "and the mod stays off a path other overlay mods patch as well. Try this if the game will not start alongside another "
                          "overlay mod; it can be set as WrapSwapChain in MasterLooter.ini without launching the game."))
                Settings::MarkDirty();
        }
        OnOff("Item database", ItemDb::Loaded(), "loaded", "missing MasterLooter.items.tsv");
        if (ItemDb::Loaded()) { ImGui::SameLine(); ImGui::TextDisabled(TR("%d items, %d classes, %d tags"), ItemDb::Count(), static_cast<int>(ItemDb::Classes().size()), static_cast<int>(ItemDb::Tags().size())); }

        Section(TR("Loot engine"));
        OnOff("Engine", s.started, s.note, "not started");
        OnOff("Game functions", s.resolved, "resolved", "missing");
        OnOff("Game-thread pump", s.hooked, s.pump, "none");
        OnOff("World (actor manager)", s.actorManager, "found", "waiting");
        if (s.playerFound)
        {
            ImGui::TextUnformatted(TR("Player")); s_statusLabel.Next();
            if (s.bagSlots > 0) ImGui::TextColored(s.bagFull ? kWarn : kGood, TR("entity %08X, bag %d of %d slots, %d items across every store"), s.playerEid, s.bagUsed, s.bagSlots, s.inventoryItems);
            else ImGui::TextColored(s.bagFull ? kWarn : kGood, TR("entity %08X, %d items across every store"), s.playerEid, s.inventoryItems);
            if (s.bagFull) { ImGui::SameLine(); ImGui::TextColored(kWarn, TR("  bag full")); }
        }
        else OnOff("Player", false, "", "not found yet");
        OnOff("Event descriptors", s.descriptors == 3, "3 of 3", s.descriptors ? "incomplete" : "not resolved yet");
        OnOff("Sending events", s.sendAllowed, "allowed", "not yet");
        OnOff("Route id", s.routeKnown, "learned from the game", "using the player's own field");
        OnOff("Ownership oracle", s.ownerOracle, "captured", "waiting for the game to check an item");
        // The pet-looting switch is the one setting in the mod that cannot
        // work at all when its hook is missing, and the line saying so goes
        // in at startup, long out of the log panel by the time anyone looks.
        OnOff("Stop pets looting", loot::hooks::PetLootingHooked(), "hooked, both switches work",
              "not available on this build, neither switch does anything");
        {
            const ml::game::WorldMapSnapshot wm = ml::game::ReadWorldMapSnapshot();
            ImGui::TextUnformatted(TR("World map state")); s_statusLabel.Next();
            if (wm.known)
                ImGui::TextColored(wm.open ? kGood : kTextDim,
                    TR("hits %llu | root %p | map %s | +AF8 %.5f | +B30 %02X | +B34 %02X | +B35 %02X | +B54 %08X | +B5C %d"),
                    static_cast<unsigned long long>(wm.hits), reinterpret_cast<void*>(wm.root),
                    wm.open ? TR("open") : TR("closed"), wm.mapSpan,
                    static_cast<unsigned>(wm.b30), static_cast<unsigned>(wm.b34), static_cast<unsigned>(wm.b35),
                    wm.b54, wm.stateB5C);
            else
                ImGui::TextDisabled(TR("waiting for map update hook (hits %llu)"), static_cast<unsigned long long>(wm.hits));
        }
        const char* tbl = s.itemTable == 1 ? "rows verified against our database" : s.itemTable == 2 ? "names readable, rows differ" : s.itemTable == -1 ? "unavailable" : "not probed yet";
        OnOff("Item table", s.itemTable > 0, tbl, tbl);
        ImGui::Text(TR("Scans %ld, events sent %ld, pump ticks %ld, guarded faults %ld, node kinds learned %d"), s.scans, s.sent, s.pumpTicks, s.faults, s.learned);
        ImGui::Text(TR("This session: %ld picked up, %ld gathered, %ld caught, %ld carcasses"),
                    loot::SessionCount(static_cast<int>(events::Action::Take)), loot::SessionCount(static_cast<int>(events::Action::Gather)),
                    loot::SessionCount(static_cast<int>(events::Action::Catch)), loot::SessionCount(static_cast<int>(events::Action::Search)));

        if (ImGui::TreeNode("Signatures"))
        {
            for (int i = 0; i < game::SigCount(); ++i)
            {
                const game::SigResult& r = game::Sig(i);
                if (r.addr) ImGui::TextColored(kGood, TR("%-18s +0x%llX"), r.name, static_cast<unsigned long long>(mem::Rva(r.addr)));
                else ImGui::TextColored(r.required ? kWarn : kMuted, TR("%-18s %s (%zu hits)%s"), r.name, r.hits ? "ambiguous" : "missing", r.hits, r.required ? "  required" : "  optional");
            }
            ImGui::TreePop();
        }

        Section(TR("Recent loot"));
        static loot::Recent recent[12];
        const int rn = loot::CopyRecent(recent, 12);
        if (!rn) ImGui::TextDisabled(TR("nothing taken yet this session"));
        for (int i = 0; i < rn; ++i) ImGui::TextUnformatted(recent[i].text);

        Section(TR("Log"));
        static std::vector<std::string> lines;
        Log::Snapshot(lines, 80);
        if (ImGui::BeginChild("log", ImVec2(0, 240.0f * g_scale), ImGuiChildFlags_Borders))
        {
            // Every line is "[HH:MM:SS.mmm] [level] text", so the level sits at
            // a fixed offset and the panel can colour by it. Only the two lines
            // anybody scrolls this panel looking for are coloured: something
            // that failed, and something that came up that had to. The rest
            // stays plain so the colours mean something.
            for (const auto& l : lines)
            {
                const char* lvl = l.size() > 21 ? l.c_str() + 16 : nullptr;
                if (lvl && !strncmp(lvl, "error", 5))    ImGui::TextColored(kWarn, "%s", l.c_str());
                else if (lvl && !strncmp(lvl, "ok", 2))  ImGui::TextColored(kGood, "%s", l.c_str());
                else                                     ImGui::TextUnformatted(l.c_str());
            }
            if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2.0f) ImGui::SetScrollHereY(1.0f);
        }
        ImGui::EndChild();
    }

    // --- Storage tab --------------------------------------------------------
    // Private Storage Master's settings, when that plugin is installed. It has
    // no menu of its own and owns its ini; this tab reads and writes through
    // its exported interface (storage_link.h) and never touches the file.
    static PsmSettings s_psm{};
    static bool        s_psmFetched = false;
    static char        s_psmWhy[256] = "";
    static unsigned    s_psmPadWidest = 0, s_psmPadLast = 0, s_psmPadPrev = 0;
    constexpr int      kPsmKeyTarget = 200;   // g_rebindTarget for key rows, 200..210
    constexpr int      kPsmBlockRow  = PSM_STORAGES + 1;   // the key-block toggle, after the dump key
    // PSM 1.0.1's key block, which PsmSettings has no room for. Valid only
    // when the plugin exports both halves and the last read succeeded.
    static PsmKeyBlock s_psmBlock{};
    static bool        s_psmBlockOk = false;
    // Auto-store, from a Private Storage Master that exports it. Valid only
    // when the last read succeeded.
    static PsmAutoStore s_psmAuto{};
    static bool         s_psmAutoOk = false;
    // The Weapon's Pot (MJ7L's Weapon's Pot mod), a store-loot target that only
    // shows while that mod's storage is in the game.
    static PsmWeaponsPot s_psmPot{};
    static bool          s_psmPotOk = false;
    // Items auto-store never moves, -1 until read.
    static uint16_t     s_psmNever[PSM_NEVER_MOVE_MAX] = {};
    static int          s_psmNeverN = -1;
    // The order it offers an item to the storages, so the list reads as it works.
    static const int kPsmAutoOrder[] = { 4, 8, 1, 3, 6, 5, 2, 0 };
    constexpr int      kPsmPadTarget = 220;   // pad rows, 220..228

    static const char* const kPsmHelp[PSM_STORAGES] = {
        "Private Storage, the storage box at camp.",
        "The Gatherables Chest in your house.",
        "The Wardrobe in your house.",
        "The Kuku Cooler in your house.",
        "The Collectibles Chest in your house. It takes one of each collectible.",
        "Camp Straw, the camp feed bin.",
        "Bird Feed, the bird feeder at camp.",
        "Camp Provisions, the warehouse for packaged trade goods kept at town warehouse keepers.",
        "Abyss gear storage, which the game calls the Kuku Pot bag.",
    };

    static void PsmLogApply(const char* what, bool ok, const char* why);

    static void PsmFetch(const psm::Api* api)
    {
        s_psm.size = sizeof s_psm;
        if (api->getSettings(&s_psm)) s_psmFetched = true;
        s_psmBlock.size = sizeof s_psmBlock;
        s_psmBlockOk = api->getKeyBlock && api->getKeyBlock(&s_psmBlock, 0);
        s_psmAuto.size = sizeof s_psmAuto;
        s_psmAutoOk = api->getAutoStore && api->getAutoStore(&s_psmAuto, 0);
        s_psmPot.size = sizeof s_psmPot;
        s_psmPotOk = api->getWeaponsPot && api->getWeaponsPot(&s_psmPot, 0);
        s_psmNeverN = api->getNeverMove ? api->getNeverMove(s_psmNever, PSM_NEVER_MOVE_MAX, 0) : -1;
    }

    static bool PsmApplyNever(const psm::Api* api, const uint16_t* items, int n, const char* what)
    {
        char why[256] = {};
        const bool ok = api->applyNeverMove(items, n, why, sizeof why) != 0;
        if (Settings::Get().debugLog)
            LOG("[storage] never-move list %s %s: %d items%s%s", what, ok ? "saved" : "refused", n, why[0] ? " | " : "", why);
        if (ok) s_psmWhy[0] = 0;
        else snprintf(s_psmWhy, sizeof s_psmWhy, "%s", why[0] ? why : TR("Private Storage Master refused the change"));
        PsmFetch(api);
        return ok;
    }

    static const char* PsmItemName(uint16_t row)
    {
        const Item* it = ItemDb::ByRow(row);
        return it && !it->name.empty() ? it->Label() : nullptr;
    }

    // Items auto-store always leaves in the bag. PSM keeps the list and saves it;
    // this edits a copy and hands the whole list back on every change.
    static void PsmNeverMoveList(const psm::Api* api)
    {
        if (!api->getNeverMove || s_psmNeverN < 0) return;
        ImGui::TextUnformatted(TR("Never move"));
        // Two strings, so the first keeps its translations. The Arrow joined
        // Private Storage Master's defaults in its 1.1.4 after Fyreon87's log
        // of 24 September 2026 showed arrows picked back up going to storage.
        Help((std::string(TR("Items auto-store always leaves in the bag. The default is every currency: silver, coin pouches, gold bars, camp funds and supplies, tokens and bonds. Reset to defaults below puts that list back."))
              + "\n\n" + TR("Since Private Storage Master 1.1.4 the Arrow is on it by default as well, so arrows you pick back up stay in the quiver.")).c_str());
        int drop = -1;
        if (ImGui::BeginChild("##nevermove", ImVec2(0, 150 * g_scale), ImGuiChildFlags_Borders))
        {
            if (!s_psmNeverN) ImGui::TextDisabled("%s", TR("Empty: auto-store may move anything a storage takes."));
            for (int i = 0; i < s_psmNeverN; ++i)
            {
                ImGui::PushID(500 + i);
                if (ImGui::SmallButton(TR("Remove"))) drop = i;
                ImGui::SameLine();
                if (const char* name = PsmItemName(s_psmNever[i])) ImGui::TextUnformatted(name);
                else ImGui::TextDisabled(TR("item %u"), static_cast<unsigned>(s_psmNever[i]));
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        if (drop >= 0)
        {
            uint16_t next[PSM_NEVER_MOVE_MAX];
            int n = 0;
            for (int i = 0; i < s_psmNeverN; ++i) if (i != drop) next[n++] = s_psmNever[i];
            PsmApplyNever(api, next, n, "remove");
        }

        static char query[64] = "";
        if (s_psmNeverN >= PSM_NEVER_MOVE_MAX)
        {
            ImGui::TextDisabled(TR("The list is full at %d items."), PSM_NEVER_MOVE_MAX);
            return;
        }
        ImGui::SetNextItemWidth(320 * g_scale);
        ImGui::InputTextWithHint("##neveradd", TR("add an item: type 3+ letters of its name"), query, sizeof query);
        const std::string q = Lower(query);
        if (q.size() < 3) return;
        int shown = 0;
        for (const Item& it : ItemDb::All())
        {
            const int gameRow = ItemDb::GameRow(it);
            if (gameRow < 0 || gameRow > 0xFFFF || it.name.empty() || !Contains(it.name, q)) continue;
            bool listed = false;
            for (int i = 0; i < s_psmNeverN; ++i) if (s_psmNever[i] == gameRow) listed = true;
            if (listed) continue;
            if (++shown > 8) { ImGui::TextDisabled("%s", TR("more matches; type more of the name")); break; }
            ImGui::PushID(600 + shown);
            if (ImGui::SmallButton(TR("Add")))
            {
                uint16_t next[PSM_NEVER_MOVE_MAX];
                for (int i = 0; i < s_psmNeverN; ++i) next[i] = s_psmNever[i];
                next[s_psmNeverN] = static_cast<uint16_t>(gameRow);
                if (PsmApplyNever(api, next, s_psmNeverN + 1, "add")) query[0] = 0;
                ImGui::PopID();
                break;
            }
            ImGui::SameLine();
            ImGui::TextUnformatted(it.Label());
            ImGui::PopID();
        }
        if (!shown) ImGui::TextDisabled("%s", TR("no item by that name that is not listed already"));
    }

    static bool PsmApplyAuto(const psm::Api* api, const char* what = "auto-store")
    {
        s_psmAuto.size = sizeof s_psmAuto;
        char why[256] = {};
        const bool ok = api->applyAutoStore(&s_psmAuto, why, sizeof why) != 0;
        if (Settings::Get().debugLog)
            LOG("[storage] %s %s: on %d, storages %d %d %d %d %d %d %d %d %d, only what was picked up %d%s%s", what,
                ok ? "saved" : "refused", s_psmAuto.enabled, s_psmAuto.storages[0], s_psmAuto.storages[1], s_psmAuto.storages[2],
                s_psmAuto.storages[3], s_psmAuto.storages[4], s_psmAuto.storages[5], s_psmAuto.storages[6], s_psmAuto.storages[7],
                s_psmAuto.storages[8], s_psmAuto.onlyGained, why[0] ? " | " : "", why);
        if (ok) s_psmWhy[0] = 0;
        else snprintf(s_psmWhy, sizeof s_psmWhy, "%s", why[0] ? why : TR("Private Storage Master refused the change"));
        // Read back what it kept.
        PsmFetch(api);
        return ok;
    }

    static bool PsmApplyPot(const psm::Api* api, const char* what = "Weapon's Pot")
    {
        s_psmPot.size = sizeof s_psmPot;
        char why[256] = {};
        const bool ok = api->applyWeaponsPot(&s_psmPot, why, sizeof why) != 0;
        if (Settings::Get().debugLog)
            LOG("[storage] %s %s: store loot there %d%s%s", what, ok ? "saved" : "refused", s_psmPot.autoStore, why[0] ? " | " : "", why);
        if (ok) snprintf(s_psmWhy, sizeof s_psmWhy, "%s", why);   // empty, or what was turned off
        else snprintf(s_psmWhy, sizeof s_psmWhy, "%s", why[0] ? why : TR("Private Storage Master refused the change"));
        PsmFetch(api);
        return ok;
    }

    static bool PsmApplyBlock(const psm::Api* api, const char* what = "key block")
    {
        s_psmBlock.size = sizeof s_psmBlock;
        char why[256] = {};
        const bool ok = api->applyKeyBlock(&s_psmBlock, why, sizeof why) != 0;
        PsmLogApply(what, ok, why);
        if (ok) s_psmWhy[0] = 0;
        else snprintf(s_psmWhy, sizeof s_psmWhy, "%s", why[0] ? why : TR("Private Storage Master refused the change"));
        // It turns a clashing toggle off, so show what it kept.
        PsmFetch(api);
        return ok;
    }

    // Every save the tab makes, what it sent and what came back. Private
    // Storage Master logs its own saves only while its detailed log is on, and
    // a reset to defaults turns that off, so a reset that worked left nothing
    // in either log on 18 September 2026 and could not be told from one that
    // never ran.
    static void PsmLogApply(const char* what, bool ok, const char* why)
    {
        if (!Settings::Get().debugLog) return;
        LOG("[storage] %s %s: on %d, detailed log %d, sizes %d %d %d %d %d %d %d %d %d, leave alone %d, expansions %d, "
            "key block %s, toggle vk %02X mods %u%s%s",
            what, ok ? "saved" : "refused", s_psm.enabled, s_psm.debugLog,
            s_psm.slots[0], s_psm.slots[1], s_psm.slots[2], s_psm.slots[3], s_psm.slots[4], s_psm.slots[5], s_psm.slots[6],
            s_psm.slots[7], s_psm.slots[8], s_psm.leaveCapacityAlone, s_psm.privateStorageExpansions,
            s_psmBlockOk ? (s_psmBlock.on ? "on" : "off") : "not offered", s_psmBlock.toggleKey.vk, s_psmBlock.toggleKey.mods,
            why && why[0] ? " | " : "", why && why[0] ? why : "");
    }

    static bool PsmApply(const psm::Api* api, const char* what = "settings")
    {
        s_psm.size = sizeof s_psm;
        char why[256] = {};
        const bool ok = api->applySettings(&s_psm, why, sizeof why) != 0;
        PsmLogApply(what, ok, why);
        if (ok) snprintf(s_psmWhy, sizeof s_psmWhy, "%s", why);   // empty, or what was turned off (a Weapon's Pot binding)
        else snprintf(s_psmWhy, sizeof s_psmWhy, "%s", why[0] ? why : TR("Private Storage Master refused the change"));
        // It turns a duplicate binding off, so show what it kept.
        PsmFetch(api);
        return ok;
    }

    static int PsmBits(unsigned v)
    {
        int n = 0;
        for (; v; v &= v - 1) ++n;
        return n;
    }

    // Who else uses this key: another storage, the dump key, the key-block
    // toggle, or one of Master Looter's own.
    static const char* PsmKeyClash(const psm::Api* api, int row, PsmKey k, const Config& c)
    {
        if (!k.vk) return nullptr;
        const int last = s_psmBlockOk ? kPsmBlockRow : PSM_STORAGES;
        for (int i = 0; i <= last; ++i)
        {
            if (i == row) continue;
            const PsmKey o = i < PSM_STORAGES ? s_psm.keys[i] : i == PSM_STORAGES ? s_psm.dumpKey : s_psmBlock.toggleKey;
            if (o.vk == k.vk && o.mods == k.mods)
                return i < PSM_STORAGES ? api->storageName(i) : i == PSM_STORAGES ? TR("the size dump") : TR("the key-block toggle");
        }
        // The Weapon's Pot's row passes 99.
        if (row != 99 && s_psmPotOk && s_psmPot.installed && s_psmPot.key.vk == k.vk && s_psmPot.key.mods == k.mods)
            return api->storageName(PSM_WEAPONS_POT);
        // Master Looter's keys are bare and stay quiet while Ctrl or Alt is
        // held (State::HotkeysFree), so only a bare key or a Shift one can
        // reach them, and a Shift one only while the key block is off.
        if (k.mods & (PSM_MOD_CTRL | PSM_MOD_ALT)) return nullptr;
        if (k.mods && s_psmBlockOk && s_psmBlock.on) return nullptr;
        if (k.vk == c.menuKey || k.vk == c.keyToggle || k.vk == c.keyBurst || k.vk == c.keyWatch || k.vk == c.keyOwned || k.vk == c.keyMarkChest)
            return TR("a Master Looter key");
        return nullptr;
    }

    static const char* PsmPadClash(const psm::Api* api, int row, PsmPad p, const Config& c)
    {
        if (!p.press) return nullptr;
        for (int i = 0; i < PSM_STORAGES; ++i)
            if (i != row && s_psm.pads[i].press == p.press && s_psm.pads[i].hold == p.hold) return api->storageName(i);
        if (row != 99 && s_psmPotOk && s_psmPot.installed && s_psmPot.pad.press == p.press && s_psmPot.pad.hold == p.hold)
            return api->storageName(PSM_WEAPONS_POT);
        const unsigned mask = static_cast<unsigned>(p.hold | p.press);
        if (mask == c.padMenu || mask == c.padToggle || mask == c.padOwned || mask == c.padBurst || mask == c.padWatch)
            return TR("a Master Looter shortcut");
        return nullptr;
    }

    // Key with Ctrl, Shift or Alt. Master Looter's own KeyRow takes a bare key;
    // storage keys are usually Ctrl+F-something, so this one keeps the modifiers.
    static bool PsmKeyRow(const psm::Api* api, const char* label, const char* help, PsmKey& key, int target, int row, const Config& c)
    {
        State& st = State::Get();
        bool changed = false;
        ImGui::PushID(target);
        ImGui::TextUnformatted(label);
        if (help) Help(help);
        s_rowLabel.Next();
        char text[48];
        api->keyText(key, text, sizeof text);
        ImGui::TextUnformatted(text);
        s_rowValue.Next();
        if (st.rebindCapture && g_rebindTarget == target)
        {
            ImGui::TextColored(Accent(), TR("press a key, with Ctrl, Shift or Alt if you want (Escape cancels)"));
            for (int k = 0x08; k < 0xFF; ++k)
            {
                if (k == VK_SHIFT || k == VK_CONTROL || k == VK_MENU || (k >= VK_LSHIFT && k <= VK_RMENU) || k == VK_LWIN || k == VK_RWIN) continue;
                if (!KeyDown(k)) continue;
                if (k != VK_ESCAPE)
                {
                    key.vk = static_cast<uint8_t>(k);
                    key.mods = static_cast<uint8_t>((KeyDown(VK_CONTROL) ? PSM_MOD_CTRL : 0) | (KeyDown(VK_SHIFT) ? PSM_MOD_SHIFT : 0) |
                                                    (KeyDown(VK_MENU) ? PSM_MOD_ALT : 0));
                    changed = true;
                }
                st.rebindCapture = false;
                g_rebindTarget = -1;
                break;
            }
        }
        else if (!st.rebindCapture)
        {
            if (ImGui::SmallButton(TR("Rebind"))) { st.rebindCapture = true; g_rebindTarget = target; }
            if (key.vk) { ImGui::SameLine(); if (ImGui::SmallButton(TR("Clear"))) { key = PsmKey{}; changed = true; } }
            if (const char* clash = PsmKeyClash(api, row, key, c)) { ImGui::SameLine(); ImGui::TextColored(kWarn, TR("also %s"), clash); }
        }
        ImGui::PopID();
        return changed;
    }

    // A storage combo is held buttons plus one pressed button, and the order
    // matters: LB+LS is hold LB, click the stick. Capture remembers which
    // button went down last and makes that the pressed one.
    static bool PsmPadRow(const psm::Api* api, const char* label, PsmPad& pad, int target, int row, const Config& c)
    {
        State& st = State::Get();
        bool changed = false;
        ImGui::PushID(target);
        ImGui::TextUnformatted(label);
        s_rowLabel.Next();
        char text[48];
        api->padText(pad, text, sizeof text);
        ImGui::TextDisabled("%s", text);
        s_rowValue.Next();
        if (st.rebindCapture && g_rebindTarget == target)
        {
            const unsigned held = hooks::PadButtons();
            const unsigned fresh = held & ~s_psmPadPrev;
            if (fresh)
            {
                s_psmPadLast = fresh & (~fresh + 1);
                s_psmPadWidest |= held;
            }
            s_psmPadPrev = held;
            const bool done = !held && PsmBits(s_psmPadWidest) >= 2;
            if (KeyDown(VK_ESCAPE)) { st.rebindCapture = false; g_rebindTarget = -1; s_psmPadWidest = s_psmPadLast = s_psmPadPrev = 0; }
            else if (done)
            {
                pad.press = static_cast<uint16_t>(s_psmPadLast);
                pad.hold = static_cast<uint16_t>(s_psmPadWidest & ~s_psmPadLast);
                changed = true;
                st.rebindCapture = false;
                g_rebindTarget = -1;
                s_psmPadWidest = s_psmPadLast = s_psmPadPrev = 0;
            }
            else if (!held && s_psmPadWidest) s_psmPadWidest = s_psmPadLast = 0;   // one button is not a combo, start over
            else if (s_psmPadWidest)
            {
                PsmPad preview{static_cast<uint16_t>(s_psmPadWidest & ~s_psmPadLast), static_cast<uint16_t>(s_psmPadLast)};
                api->padText(preview, text, sizeof text);
                ImGui::TextColored(Accent(), TR("%s, let go to keep it"), text);
            }
            else ImGui::TextColored(Accent(), TR("hold a button, then press the one that opens it (Escape cancels)"));
        }
        else if (!st.rebindCapture)
        {
            if (ImGui::SmallButton(TR("Set"))) { st.rebindCapture = true; g_rebindTarget = target; s_psmPadWidest = s_psmPadLast = 0; s_psmPadPrev = hooks::PadButtons(); }
            if (pad.press) { ImGui::SameLine(); if (ImGui::SmallButton(TR("Clear"))) { pad = PsmPad{}; changed = true; } }
            if (const char* clash = PsmPadClash(api, row, pad, c)) { ImGui::SameLine(); ImGui::TextColored(kWarn, TR("also %s"), clash); }
        }
        ImGui::PopID();
        return changed;
    }

    // The item stack multiplier, from Stack Master or from Private Storage
    // Master, whichever is applying it. Nothing here knows which: the link
    // picks the provider and this edits it. The multiplier is read at startup
    // by that mod, so a change here only shows in the game after a restart,
    // which the tab says in three places because it is the one thing that
    // confuses people about the feature.
    static char s_stackWhy[192] = {};

    static void TabStacks(Config&)
    {
        const stack::Api* api = stack::Get();
        if (!api)
        {
            ImGui::TextColored(kWarn, TR("Item stacks: %s"), stack::Why());
            ImGui::TextWrapped("%s", TR("This tab needs Stack Master, or a build of Private Storage Master that raises stack limits."));
            return;
        }
        StackStatus s{};
        s.size = sizeof s;
        if (!api->getStatus(&s))
        {
            ImGui::TextColored(kWarn, "%s", TR("That mod did not hand over its stack settings."));
            return;
        }

        ImGui::Text(TR("%s %s for game build %s"), s.provider, s.version, s.gameVersion);
        ImGui::TextDisabled("%s", TR("Every stackable item's limit is multiplied when the game starts. The setting is saved in that mod's own ini as soon as you pick it."));
        if (s_stackWhy[0]) ImGui::TextColored(kWarn, "%s", s_stackWhy);
        if (stack::RefusedOther()[0]) ImGui::TextColored(kWarn, "%s", stack::RefusedOther());
        // liveRaise arrived after the first layout, so it counts only when the
        // provider says it wrote that far. A provider built before it fills
        // less and the tab keeps the old wording, which is still true there.
        const bool liveOk = s.size >= static_cast<uint32_t>(STACK_STATUS_V1) + sizeof s.liveRaise;
        const bool live = liveOk && s.liveRaise != 0;
        // stackSize came later still, with Stack Master 1.0.6. When it is set
        // every stack is that size and the multiplier the provider reports is
        // only what its ini holds, so the tab names the size and offers no
        // multiplier, which the provider would refuse anyway.
        const bool sizeOk = s.size >= static_cast<uint32_t>(offsetof(StackStatus, stackSize) + sizeof s.stackSize);
        const int fixedSize = sizeOk && s.stackSize > 1 ? s.stackSize : 0;
        // A raise still waiting where the provider can apply one means the
        // game was busy with a storage screen, a shop, a cutscene or a load
        // when it was picked. The value is saved either way, so picking it
        // again out in the world costs nothing and saves the restart.
        if (s.restartNeeded && live && s.multiplierSetting > s.multiplier)
            ImGui::TextColored(kGold, "%s", TR("Waiting for a restart, or pick it again out in the world and it takes hold at once."));
        else if (s.restartNeeded)
            ImGui::TextColored(kGold, "%s", TR("Restart the game for the multiplier you picked to take effect."));
        else if (live)
            ImGui::TextColored(kGoldDim, "%s", TR("A bigger multiplier takes hold as soon as you pick it. A smaller one waits for the next launch."));

        Section(TR("Status"));
        OnOff("Raising stack limits", s.applying != 0, "yes", "no");
        ImGui::TextUnformatted(TR("Why")); s_statusLabel.Next();
        ImGui::TextColored(s.applying ? kGood : kMuted, "%s", stack::StandDownText(s.standDownReason));
        ImGui::TextUnformatted(TR("This launch")); s_statusLabel.Next();
        // Named here as well as in the line above, because with both mods
        // installed the one applying the multiplier is not the one a player
        // went looking for.
        if (fixedSize)        ImGui::TextColored(kGood, TR("every stack at least %d, by %s"), fixedSize, s.provider);
        else if (s.multiplier > 1) ImGui::TextColored(kGood, TR("x%d, by %s"), s.multiplier, s.provider);
        else                  ImGui::TextColored(kMuted, "%s", TR("stacks are the size the game ships"));
        ImGui::TextUnformatted(TR("Saved")); s_statusLabel.Next();
        if (s.multiplierSetting > 1) ImGui::Text(TR("x%d"), s.multiplierSetting);
        else                         ImGui::TextUnformatted(TR("off"));
        if (s.applying && s.itemsRaised)
        {
            ImGui::TextUnformatted(TR("Items raised")); s_statusLabel.Next();
            ImGui::Text(TR("%d of %d, the rest do not stack"), s.itemsRaised, s.itemsRaised + s.itemsUnstackable);
            ImGui::TextUnformatted(TR("Largest limit")); s_statusLabel.Next();
            ImGui::Text("%lld", static_cast<long long>(s.biggest));
            // The provider's own ceiling, not the header's: a build of it
            // newer than this menu may allow more.
            if (s.ceiling > 0 && s.biggest >= s.ceiling)
                ImGui::TextDisabled(TR("Some items reached the largest stack that mod allows, %d, and stopped there."), s.ceiling);
        }

        Section(TR("Stack multiplier"));
        // A provider that has stood aside for another mod keeps standing
        // aside, so a multiplier written here would be saved, would ask for a
        // restart, and would change nothing after it. That happens when the
        // mod it stood aside for is one this build cannot talk to, which the
        // line above names.
        const bool futile = fixedSize || (!s.applying && s.standDownReason == STACK_STANDDOWN_OTHER_MOD);
        // Only one of these can promise the player somewhere to go. A mod
        // that stood aside for something this build cannot name leaves the
        // third sentence, which says so rather than pointing at nothing.
        if (fixedSize)
            ImGui::TextColored(kWarn, TR("%s sets every stack to at least %d from StackSize in its ini, so the multiplier does nothing. Set StackSize=0 there to use it."), s.provider, fixedSize);
        else if (futile && stack::RefusedModule()[0])
            ImGui::TextColored(kWarn, TR("%s is not the mod setting stack sizes, so changing it here would do nothing. Set the multiplier in %s instead."), s.provider, stack::RefusedModule());
        else if (futile)
            ImGui::TextColored(kWarn, TR("%s has stood aside for another mod, so changing it here would do nothing. That mod is not one this menu can reach, so set the multiplier in it directly."), s.provider);
        ImGui::BeginDisabled(futile);
        static const int kPicks[] = { 1, 2, 3, 5, 10, 20, 50, 100 };
        for (int i = 0; i < static_cast<int>(sizeof kPicks / sizeof kPicks[0]); ++i)
        {
            // A provider that accepts less than 100 would refuse the pick with
            // a reason; better not to offer it. Its own maximum, since that is
            // what it will measure the value against.
            if (s.maxMultiplier > 0 && kPicks[i] > s.maxMultiplier) break;
            char label[32];
            if (kPicks[i] == 1) snprintf(label, sizeof label, "%s", TR("Off"));
            else                snprintf(label, sizeof label, "x%d", kPicks[i]);
            ImGui::PushID(700 + i);
            if (ImGui::RadioButton(label, s.multiplierSetting == kPicks[i]) && s.multiplierSetting != kPicks[i])
            {
                char why[160] = {};
                // Written down because the provider's own log records what it
                // did and not who asked: a multiplier that arrived from this
                // menu and one typed into the ini read the same there.
                if (api->applyMultiplier(kPicks[i], why, sizeof why))
                {
                    s_stackWhy[0] = 0;
                    LOG("[stacks] asked %s for x%d", s.provider, kPicks[i]);
                }
                else
                {
                    snprintf(s_stackWhy, sizeof s_stackWhy, TR("%s refused the change: %s"), s.provider, why);
                    LOG_ERR("[stacks] %s refused x%d: %s", s.provider, kPicks[i], why);
                }
            }
            ImGui::PopID();
            if (i != 3 && i != 7) ImGui::SameLine();
        }
        ImGui::EndDisabled();
        if (live)
            Help("Most things the game lets you stack 100 of, so at x10 they hold 1000. It applies to everything that stacks and never to what does not, like weapons and armour, "
                 "and the deepest stacks in the game stop at the limit that mod reports above. Picking a bigger multiplier takes hold at once; a smaller one waits for the next launch, "
                 "because a stack already built cannot be shrunk under what is in it.");
        else
            Help("Most things the game lets you stack 100 of, so at x10 they hold 1000. It applies to everything that stacks and never to what does not, like weapons and armour, "
                 "and the deepest stacks in the game stop at the limit that mod reports above. The multiplier is read when the game starts, so the game has to be restarted before it shows.");
        ImGui::TextColored(kWarn, "%s", TR("Empty your big stacks before turning this down or off."));
        Help("Lowering the multiplier does not shrink a stack you already built. A slot holding more than the game now allows keeps what is in it until you take some out, "
             "and anything above the new limit can be lost.");
    }

    static void TabStorage(Config& c)
    {
        const psm::Api* api = psm::Get();
        if (!api)
        {
            ImGui::TextColored(kWarn, TR("Private Storage Master: %s"), psm::Why());
            ImGui::TextWrapped("%s", TR("This tab needs a build of Private Storage Master that matches this version of Master Looter."));
            return;
        }

        PsmStatus status{};
        status.size = sizeof status;
        api->getStatus(&status);
        // Take the plugin's settings fresh unless a slider or field here is mid-edit,
        // so a hand edit of the ini and Reload show up.
        if (!s_psmFetched || !ImGui::IsAnyItemActive()) PsmFetch(api);

        ImGui::Text(TR("Private Storage Master %s for game build %s"), status.version, status.gameVersion);
        ImGui::TextDisabled("%s", TR("Its settings live in PrivateStorageMaster.ini beside the plugin. Changes here are saved there at once."));
        if (s_psmWhy[0]) ImGui::TextColored(kWarn, "%s", s_psmWhy);
        if (status.restartNeeded) ImGui::TextColored(kGold, "%s", TR("Some changes take effect the next time the game starts."));

        Section(TR("Status"));
        OnOff("Storage keys", status.storageReady != 0, "working", status.enabled ? "off, see the error below" : "off, the mod is disabled");
        OnOff("Storage sizes", status.capacityHooked != 0, "set this launch", "left as the game has them");
        OnOff("Game window", status.keyWindowFound != 0, "found", "not found, bound keys also reach the game");
        ImGui::TextUnformatted(TR("Controller")); s_statusLabel.Next();
        if (status.padSlot >= 0) ImGui::TextColored(kGood, TR("on XInput slot %d"), status.padSlot);
        else ImGui::TextColored(kMuted, "%s", TR("none seen"));
        ImGui::TextUnformatted(TR("Open now")); s_statusLabel.Next();
        ImGui::TextUnformatted(status.openStorage >= 0 ? api->storageName(status.openStorage) : TR("nothing"));
        if (status.oldModLoaded)
            ImGui::TextColored(kWarn, "%s", TR("PrivateStorageAnywhere.asi is also installed. The two change the same parts of the game; remove that one."));
        if (status.imported)
            ImGui::TextDisabled("%s", TR("The key bindings were brought over from PrivateStorageAnywhere.ini on the first run."));
        if (status.lastError[0])
        {
            ImGui::TextUnformatted(TR("Last error")); s_statusLabel.Next();
            ImGui::TextColored(kWarn, "%s", status.lastError);
        }

        Section(TR("General"));
        {
            bool enabled = s_psm.enabled != 0;
            if (CfgToggle(TR("Private Storage Master on"), &enabled, "Takes effect next launch.")) { s_psm.enabled = enabled; PsmApply(api); }
            bool debug = s_psm.debugLog != 0;
            const char* dbgHelp = api->getKeyBlock
                ? "Writes every key press, open and close to PrivateStorageMaster.log, and keeps the last five sessions. Off, the log keeps the startup summary, errors and the size dump, and the last two sessions."
                : "Writes every key press, open and close to PrivateStorageMaster.log. Off, the log keeps the startup summary, errors and the size dump.";
            if (CfgToggle(TR("Detailed log"), &debug, dbgHelp)) { s_psm.debugLog = debug; PsmApply(api); }
        }

        Section(TR("Store loot"));
        if (!api->getAutoStore)
            ImGui::TextDisabled("%s", TR("Storing loot needs a newer Private Storage Master."));
        else if (!s_psmAutoOk)
            ImGui::TextColored(kWarn, "%s", TR("Private Storage Master did not hand over its store loot settings."));
        else
        {
            const bool avail = s_psmAuto.available != 0;
            if (!avail) ImGui::TextColored(kWarn, "%s", TR("Not on this game version: Private Storage Master could not find the move it needs."));
            ImGui::BeginDisabled(!avail);
            bool on = s_psmAuto.enabled != 0;
            if (CfgToggle(TR("Put what Master Looter picks up into storage"), &on,
                          "A moment after an item lands in the bag, Private Storage Master moves it into the first storage below that takes it, the same move you would make at the storage. "
                          "Only what Master Looter picked up is moved, never what you picked up by hand, and from a body or a carcass only what your item rules allow. Nothing moves while a storage is open or outside free play, "
                          "keys, documents, quest items and anything on the never-move list stay put, and what no storage takes stays in the bag."))
            { s_psmAuto.enabled = on; PsmApplyAuto(api); }
            if (CfgToggle(TR("Show a notice when loot is stored"), &c.notifyAutoStore,
                          "At most one line a second, naming each storage and how many went into it. Off, nothing is shown and it goes to the log only."))
                Settings::MarkDirty();
            if (CfgToggle(TR("Store what your pet loots from bodies"), &c.petLootToStorage,
                          "A pet or a companion that loots a body puts what it found in your bag. On, those items go to storage the same way as Master Looter's own pickups, as long as your item rules allow them. "
                          "Loose items a pet picks up are reported by the game as your own pickups, so those stay in the bag."))
                Settings::MarkDirty();
            ImGui::BeginDisabled(!on);
            ImGui::TextDisabled("%s", TR("Each item goes to the first storage in this list that takes it."));
            if (s_psmPotOk && s_psmPot.installed)
            {
                ImGui::PushID(400 + PSM_WEAPONS_POT);
                bool pot = s_psmPot.autoStore != 0;
                if (CfgToggle(api->storageName(PSM_WEAPONS_POT), &pot)) { s_psmPot.autoStore = pot; PsmApplyPot(api); }
                ImGui::PopID();
            }
            for (const int i : kPsmAutoOrder)
            {
                ImGui::PushID(400 + i);
                bool st = s_psmAuto.storages[i] != 0;
                if (CfgToggle(api->storageName(i), &st)) { s_psmAuto.storages[i] = st; PsmApplyAuto(api); }
                ImGui::PopID();
            }
            bool only = s_psmAuto.onlyGained != 0;
            if (CfgToggle(TR("Only move what was picked up"), &only,
                          "On, only the amount that just arrived is moved, so food and potions you already carried stay in the bag. Off, the whole stack goes."))
            { s_psmAuto.onlyGained = only; PsmApplyAuto(api); }
            ImGui::EndDisabled();
            PsmNeverMoveList(api);
            ImGui::EndDisabled();
        }

        Section(TR("Keys"));
        Help("A key or controller combo opens that storage from anywhere, and again closes it. Another storage's key switches straight to it.");
        bool dirty = false;
        for (int i = 0; i < PSM_STORAGES; ++i)
            dirty |= PsmKeyRow(api, api->storageName(i), kPsmHelp[i], s_psm.keys[i], kPsmKeyTarget + i, i, c);
        // The Weapon's Pot (MJ7L's Weapon's Pot mod), only while it is installed. Its key is saved on its own.
        if (s_psmPotOk && s_psmPot.installed &&
            PsmKeyRow(api, api->storageName(PSM_WEAPONS_POT), nullptr, s_psmPot.key,
                      kPsmKeyTarget + 11, 99, c))
            PsmApplyPot(api);
        dirty |= PsmKeyRow(api, TR("Write the size dump to the log"), nullptr, s_psm.dumpKey, kPsmKeyTarget + PSM_STORAGES, PSM_STORAGES, c);
        if (s_psmBlockOk)
        {
            bool on = s_psmBlock.on != 0;
            if (CfgToggle(TR("Hold other keys back while Ctrl is down"), &on,
                          "While Ctrl, or any modifier your storage keys use, is held, other keys are kept from the game, so a slip off a storage key does not fire a skill. "
                          "Movement, Space, Tab, Enter, Escape, Alt+F4 and the keys the game uses with Ctrl (Z, Shift, +) still go through."))
            { s_psmBlock.on = on; PsmApplyBlock(api); }
            if (PsmKeyRow(api, TR("Turn that on and off"), "Turns the key block on and off while you play, and saves it.",
                          s_psmBlock.toggleKey, kPsmKeyTarget + kPsmBlockRow, kPsmBlockRow, c))
                PsmApplyBlock(api);
        }

        Section(TR("Controller"));
        Help("Hold one or more buttons, then press the one that opens the storage. The pressed button is hidden from the game while the others are held.");
        for (int i = 0; i < PSM_STORAGES; ++i)
            dirty |= PsmPadRow(api, api->storageName(i), s_psm.pads[i], kPsmPadTarget + i, i, c);
        if (s_psmPotOk && s_psmPot.installed &&
            PsmPadRow(api, api->storageName(PSM_WEAPONS_POT), s_psmPot.pad, kPsmPadTarget + PSM_STORAGES, 99, c))
            PsmApplyPot(api);
        if (dirty) PsmApply(api);

        Section(TR("Sizes"));
        ImGui::TextColored(kGoldDim, "%s", TR("Size changes take effect the next time the game starts."));
        {
            bool alone = s_psm.leaveCapacityAlone != 0;
            if (CfgToggle(TR("Leave every size alone"), &alone,
                          "For JSON capacity mods: the storage sizes below are ignored and the game, or that mod, decides."))
            { s_psm.leaveCapacityAlone = alone; PsmApply(api); }
        }
        ImGui::BeginDisabled(s_psm.leaveCapacityAlone != 0);
        for (int i = 0; i < PSM_STORAGES; ++i)
        {
            PsmSize sz{};
            sz.size = sizeof sz;
            api->getSize(i, &sz);
            ImGui::PushID(300 + i);
            ImGui::TextUnformatted(api->storageName(i));
            if (i == 0) Help("The total, purchased expansions and story slots included. The left end keeps the game's size.");
            s_rowLabel.Next();
            if (const int fixed = api->fixedSlots ? api->fixedSlots(i) : 0)
            {
                ImGui::Text("%d", fixed);
                // Bird Feed is fixed since PSM 1.1.6: birds land at the feeder
                // only while it is at least 1% full, which at 1000 slots took
                // ten slots of feed.
                if (i == 6) Help("Birds only land while the feeder is at least one percent full, so it stays at the game's size.");
                else        Help("This chest holds one of each collectible, so its slots cannot be changed.");
                ImGui::SameLine();
                if (sz.liveCapacity >= 0) ImGui::TextDisabled(TR("now %d of %d used"), sz.liveUsed, sz.liveCapacity);
                ImGui::PopID();
                continue;
            }
            // The left end of the slider is the game's own size, stored as 0.
            int floor = sz.known ? sz.gameDefault : 1;
            if (i == 0 && sz.known) floor += status.learnedExpansions;
            if (floor < 1) floor = 1;
            if (floor > PSM_MAX_SLOTS) floor = PSM_MAX_SLOTS;
            int value = s_psm.slots[i] > floor ? s_psm.slots[i] : floor;
            char fmt[64];
            if (value <= floor) snprintf(fmt, sizeof fmt, "%s", TR("game size (%d)"));
            else snprintf(fmt, sizeof fmt, "%s", "%d");
            ImGui::SetNextItemWidth(260 * g_scale);
            if (ImGui::SliderInt("##slots", &value, floor, PSM_MAX_SLOTS, fmt, ImGuiSliderFlags_AlwaysClamp))
                s_psm.slots[i] = value <= floor ? 0 : value;
            if (ImGui::IsItemDeactivatedAfterEdit()) PsmApply(api);
            ImGui::SameLine();
            if (sz.liveCapacity >= 0) ImGui::TextDisabled(TR("now %d of %d used"), sz.liveUsed, sz.liveCapacity);
            else ImGui::TextDisabled("%s", TR("load a save to see it"));
            ImGui::PopID();
        }
        {
            ImGui::TextUnformatted(TR("Private Storage expansions")); s_rowLabel.Next();
            int mode = s_psm.privateStorageExpansions < 0 ? 0 : 1;
            if (ImGui::RadioButton(TR("read from the save"), mode == 0) && mode != 0) { s_psm.privateStorageExpansions = -1; PsmApply(api); }
            ImGui::SameLine();
            if (ImGui::RadioButton(TR("set"), mode == 1) && mode != 1) { s_psm.privateStorageExpansions = status.learnedExpansions; PsmApply(api); }
            if (mode == 1)
            {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(120 * g_scale);
                int n = s_psm.privateStorageExpansions;
                if (ImGui::InputInt("##exp", &n, 10, 100)) s_psm.privateStorageExpansions = n < 0 ? 0 : (n > PSM_MAX_SLOTS ? PSM_MAX_SLOTS : n);
                if (ImGui::IsItemDeactivatedAfterEdit()) PsmApply(api);
            }
            else { ImGui::SameLine(); ImGui::TextDisabled(TR("%d last time"), status.learnedExpansions); }
            Help("How many Private Storage slots come from expansions you bought and from the story. The slider's total counts them, so the base size is the total less these.");
        }
        ImGui::EndDisabled();
        // The Weapon's Pot (MJ7L's Weapon's Pot mod): its size is that mod's own setting, so
        // "Leave every size alone" does not cover it.
        if (s_psmPotOk && s_psmPot.installed && api->getWeaponsPot)
        {
            static DWORD s_potSizeAt = 0;
            if (GetTickCount() - s_potSizeAt >= 500)
            {
                s_potSizeAt = GetTickCount();
                PsmWeaponsPot now{};
                now.size = sizeof now;
                if (api->getWeaponsPot(&now, 0)) { s_psmPot.liveUsed = now.liveUsed; s_psmPot.liveCapacity = now.liveCapacity; }
            }
            ImGui::PushID(300 + PSM_WEAPONS_POT);
            ImGui::TextUnformatted(api->storageName(PSM_WEAPONS_POT));
            s_rowLabel.Next();
            int value = s_psmPot.slots < 10 ? 10 : (s_psmPot.slots > 1400 ? 1400 : s_psmPot.slots);
            ImGui::SetNextItemWidth(260 * g_scale);
            if (ImGui::SliderInt("##slots", &value, 10, 1400, "%d", ImGuiSliderFlags_AlwaysClamp)) s_psmPot.slots = value;
            if (ImGui::IsItemDeactivatedAfterEdit()) PsmApplyPot(api);
            ImGui::SameLine();
            if (s_psmPot.liveCapacity >= 0) ImGui::TextDisabled(TR("now %d of %d used"), s_psmPot.liveUsed, s_psmPot.liveCapacity);
            else ImGui::TextDisabled("%s", TR("load a save to see it"));
            ImGui::PopID();
        }
        if (ImGui::Button(TR("Write the size dump to the log"))) api->writeDump();
        Help("Every storage's size and how many slots are in use, written to PrivateStorageMaster.log. Attach it to a size report.");

        Section(TR("Settings file"));
        if (ImGui::Button(TR("Reload from the ini"))) { api->reloadSettings(); PsmFetch(api); s_psmWhy[0] = 0; }
        ImGui::SameLine();
        if (ConfirmButton("psm-defaults", TR("Reset to defaults"), TR("Click again to reset"), true))
        {
            // Two saves, and a refusal from the first stays on screen: the
            // second one succeeding used to clear it.
            char refused[256] = "";
            PsmSettings d{};
            d.size = sizeof d;
            if (!api->getDefaults(&d)) snprintf(refused, sizeof refused, "%s", TR("Private Storage Master did not hand over its defaults"));
            else
            {
                s_psm = d;
                if (!PsmApply(api, "reset to defaults, settings")) snprintf(refused, sizeof refused, "%s", s_psmWhy);
            }
            if (api->getKeyBlock)
            {
                PsmKeyBlock b{};
                b.size = sizeof b;
                if (api->getKeyBlock(&b, 1))
                {
                    s_psmBlock = b;
                    if (!PsmApplyBlock(api, "reset to defaults, key block") && !refused[0]) snprintf(refused, sizeof refused, "%s", s_psmWhy);
                }
            }
            if (api->getAutoStore)
            {
                PsmAutoStore a{};
                a.size = sizeof a;
                if (api->getAutoStore(&a, 1))
                {
                    s_psmAuto = a;
                    if (!PsmApplyAuto(api, "reset to defaults, auto-store") && !refused[0]) snprintf(refused, sizeof refused, "%s", s_psmWhy);
                }
            }
            if (api->getWeaponsPot)
            {
                PsmWeaponsPot w{};
                w.size = sizeof w;
                if (api->getWeaponsPot(&w, 1))
                {
                    s_psmPot = w;
                    if (!PsmApplyPot(api, "reset to defaults, Weapon's Pot") && !refused[0]) snprintf(refused, sizeof refused, "%s", s_psmWhy);
                }
            }
            if (api->getNeverMove)
            {
                uint16_t d[PSM_NEVER_MOVE_MAX];
                const int n = api->getNeverMove(d, PSM_NEVER_MOVE_MAX, 1);
                if (n >= 0 && !PsmApplyNever(api, d, n, "reset to defaults") && !refused[0]) snprintf(refused, sizeof refused, "%s", s_psmWhy);
            }
            if (refused[0]) snprintf(s_psmWhy, sizeof s_psmWhy, "%s", refused);
        }
    }

    // The only thing drawn while the menu is closed: a notice that fades out.
    static void DrawNotice()
    {
        const State& st = State::Get();
        const DWORD now = GetTickCount();
        if (!st.notice[0] || static_cast<LONG>(st.noticeUntil - now) <= 0) return;
        const LONG left = static_cast<LONG>(st.noticeUntil - now);
        const float alpha = left < 600 ? left / 600.0f : 1.0f;
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        // A notice naming what the pet filter deleted, or both copies of the
        // plugin, runs longer than the screen is wide, so it wraps at 60% of
        // the width. Measured in the notice's own font, which is the larger one.
        const float wrap = disp.x * 0.6f;
        ImGui::PushFont(g_fontHead);
        const ImVec2 size = ImGui::CalcTextSize(st.notice, nullptr, false, wrap);
        ImGui::PopFont();
        const int corner = std::clamp(MapPins::GetOptions().toastCorner, 0, 3);
        const float padX = 18.0f * g_scale;
        const float padY = 9.0f * g_scale;
        const float windowW = size.x + 2.0f * padX;
        const float windowH = size.y + 2.0f * padY;
        const float margin = 18.0f * g_scale;
        const float x = (corner == 1 || corner == 3) ? disp.x - windowW - margin : margin;
        const float y = (corner >= 2) ? disp.y - windowH - 110.0f * g_scale : margin;
        ImGui::SetNextWindowPos(ImVec2(std::max(margin, x), std::max(margin, y)));
        ImGui::SetNextWindowBgAlpha(0.92f * alpha);
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * g_scale, 9 * g_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.25f * g_scale);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(kPanel.x, kPanel.y, kPanel.z, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kGold.x, kGold.y, kGold.z, 0.90f));
        if (ImGui::Begin("##mlnotice", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize |
                                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav))
        {
            ImGui::PushFont(g_fontHead);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            ImFont* headFont = g_fontHead ? g_fontHead : ImGui::GetFont();
            AddTextShadowed(dl, headFont, headFont->FontSize, pos, Vec4AlphaU32(kGold, alpha), st.notice, nullptr, wrap);
            ImGui::Dummy(size);
            ImGui::PopFont();
        }
        ImGui::End();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(3);
    }

    // The menu's cursor is virtual, and the moment ImGui is handed it decides
    // whether it is used at all. The Win32 backend polls GetCursorPos inside
    // its own NewFrame and queues a position every frame, and ImGui applies
    // queued positions in order, so the last one queued before the frame is
    // built is the one it keeps.
    //
    // This ran from Render until 13 September 2026, which is after
    // ImGui::NewFrame, so the virtual position sat in the queue until the
    // following frame and the backend's poll overwrote it every time. It read
    // as correct anyway, because the GetCursorPos detour makes that poll
    // return the virtual position as well. Where another mod owns
    // GetCursorPos the detour does not land, the poll comes back with the real
    // cursor, and the game clips the real cursor to a single pixel, so the
    // menu's pointer sits on that pixel and will not move. Sov's log of that
    // day: ImGui at 1118,684 with the virtual cursor at 1031,566 and the OS
    // cursor clipped to 1118,684..1118,684.
    struct GameMapItemMarker
    {
        const Item* item = nullptr;
        Checklist::ItemCoord coord;
        float distance = 0.0f;
    };

    // This window is drawn over the game's own map while the normal Master
    // Looter menu is closed. Coordinates and the game's inverse map scale are
    // sampled from the same root that drives the in-mod Map & Pins canvas.
    static void DrawGameMapOverlay()
    {
        const ml::game::WorldMapSnapshot map = ml::game::ReadWorldMapSnapshot();
        if (!map.known || !map.open || !std::isfinite(map.mapSpan) || map.mapSpan < 0.05f || map.mapSpan > 10.0f)
            return;

        const loot::Status status = loot::GetStatus();
        if (!status.hasPos) return;
        const RadarOptions options = MapPins::GetOptions();

        static DWORD s_refreshAt = 0;
        static float s_lastPlayerX = FLT_MAX, s_lastPlayerZ = FLT_MAX, s_lastRadius = -1.0f;
        static uint32_t s_lastCategoryMask = 0;
        static uint32_t s_lastRarityMask = UINT32_MAX;
        static uint64_t s_lastCheckVer = UINT64_MAX;
        static uint64_t s_lastChestVer = UINT64_MAX;
        static std::vector<GameMapItemMarker> s_missing;
        const uint64_t version = Checklist::Version();
        const uint64_t chestVersion = OpenedChests::Version();
        RadarCache::WorldMapCache().EnsureLoaded();
        const DWORD now = GetTickCount();
        const bool filterChanged = options.mapItemCategoryMask != s_lastCategoryMask ||
                                    options.mapRarityMask != s_lastRarityMask ||
                                    options.mapItemRadius != s_lastRadius ||
                                    version != s_lastCheckVer ||
                                    chestVersion != s_lastChestVer ||
                                    std::hypot(status.playerX - s_lastPlayerX, status.playerZ - s_lastPlayerZ) > 2.0f;
        if (!s_refreshAt || filterChanged || static_cast<DWORD>(now - s_refreshAt) >= 1200)
        {
            RadarCache::StaticQuery sq{};
            sq.px = status.playerX;
            sq.pz = status.playerZ;
            sq.radius = options.mapItemRadius;
            sq.categoryMask = options.mapItemCategoryMask;
            sq.rarityMask = options.mapRarityMask;
            sq.hideOwned = true;
            sq.hideOpenedChests = true;
            sq.acquireOnly = true;
            const std::vector<RadarCache::StaticNode>& cached =
                RadarCache::WorldMapCache().QueryStatic(sq, version, chestVersion);

            s_missing.clear();
            s_missing.reserve(cached.size());
            for (const RadarCache::StaticNode& sn : cached)
            {
                const Item* it = ItemDb::Find(sn.key);
                if (!it) continue;
                const float distance = std::hypot(sn.x - status.playerX, sn.z - status.playerZ);
                if (!std::isfinite(distance) || distance > options.mapItemRadius) continue;
                GameMapItemMarker candidate{};
                candidate.item = it;
                candidate.coord = { sn.source, sn.x, sn.y, sn.z };
                candidate.distance = distance;
                s_missing.push_back(std::move(candidate));
            }
            std::stable_sort(s_missing.begin(), s_missing.end(), [](const GameMapItemMarker& a, const GameMapItemMarker& b) {
                return a.distance < b.distance;
            });
            s_refreshAt = now;
            s_lastPlayerX = status.playerX; s_lastPlayerZ = status.playerZ;
            s_lastRadius = options.mapItemRadius; s_lastCategoryMask = options.mapItemCategoryMask;
            s_lastRarityMask = options.mapRarityMask;
            s_lastCheckVer = version; s_lastChestVer = chestVersion;
        }

        const ImVec2 display = ImGui::GetIO().DisplaySize;
        if (display.x < 640.0f || display.y < 400.0f) return;
        // The game reports its UI zoom as 2.4 / span, but its world-to-screen
        // projection uses 1 / span. The 2.4 factor made pins drift away from
        // the map during a drag and move too far when zooming.
        const float gameMapZoom = 2.4f / map.mapSpan;
        const float pixelsPerMeter = 1.0f / map.mapSpan;
        if (!std::isfinite(gameMapZoom) || !std::isfinite(pixelsPerMeter) || pixelsPerMeter <= 0.0f) return;
        // Keep the native map readable at wide zooms; below 1.38x the catalog
        // pins add more clutter than value. The nearby list remains available.
        const bool drawMapIcons = gameMapZoom >= 1.38f;
        const ImVec2 mapCenter(display.x * 0.5f, display.y * 0.5f);
        ImDrawList* markers = ImGui::GetBackgroundDrawList();
        float cursorX = 0.0f, cursorY = 0.0f;
        const bool hasCursor = ml::input::CursorOverlayPosition(&cursorX, &cursorY);
        static bool s_mapMouseWasDown = false;
        const bool mapMouseDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        const bool mapMouseClick = mapMouseDown && !s_mapMouseWasDown;
        s_mapMouseWasDown = mapMouseDown;
        const bool mapTypesPanelClick = mapMouseClick && hasCursor &&
            cursorX >= g_mapTypePanelRect.x && cursorX <= g_mapTypePanelRect.z &&
            cursorY >= g_mapTypePanelRect.y && cursorY <= g_mapTypePanelRect.w;

        // Keep the collectible filters beside the native map so they can be
        // changed without closing it or opening the mod menu.
        {
            const float panelW = 218.0f * g_scale;
            ImGui::SetNextWindowPos(ImVec2(display.x - (panelW + 16.0f * g_scale), 142.0f * g_scale), ImGuiCond_Always, ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(panelW, 0.0f));
            ImGui::SetNextWindowBgAlpha(0.90f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f * g_scale);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * g_scale, 8.0f * g_scale));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f * g_scale, 3.0f * g_scale));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3.0f * g_scale, 2.0f * g_scale));
            if (g_fontSmall) ImGui::PushFont(g_fontSmall);
            ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;
            if (ImGui::Begin("##map_item_types", nullptr, flags))
            {
                RadarOptions mapOptions = MapPins::GetOptions();
                ImDrawList* pnlDl = ImGui::GetWindowDrawList();
                ImFont* pnlFont = ImGui::GetFont();
                const float pnlSize = ImGui::GetFontSize();
                {
                    const char* lbl = TR("Map item types");
                    const ImVec2 lp = ImGui::GetCursorScreenPos();
                    const ImVec2 ls = pnlFont->CalcTextSizeA(pnlSize, FLT_MAX, 0.0f, lbl);
                    AddTextShadowed(pnlDl, pnlFont, pnlSize, lp, ImGui::ColorConvertFloat4ToU32(kGold), lbl);
                    ImGui::Dummy(ls);
                }
                for (int ci = 0; ci < static_cast<int>(ChecklistCat::Count); ++ci)
                {
                    const uint32_t bit = 1u << ci;
                    const char* name = TR(Checklist::CategoryName(static_cast<ChecklistCat>(ci)));
                    bool enabled = (mapOptions.mapItemCategoryMask & bit) != 0;
                    if (ImGui::Checkbox(name, &enabled))
                    {
                        if (enabled) mapOptions.mapItemCategoryMask |= bit;
                        else mapOptions.mapItemCategoryMask &= ~bit;
                        MapPins::SetOptions(mapOptions);
                    }
                }
                ImGui::Spacing();
                {
                    const char* lbl = TR("Map item rarity");
                    const ImVec2 lp = ImGui::GetCursorScreenPos();
                    const ImVec2 ls = pnlFont->CalcTextSizeA(pnlSize, FLT_MAX, 0.0f, lbl);
                    AddTextShadowed(pnlDl, pnlFont, pnlSize, lp, ImGui::ColorConvertFloat4ToU32(kGold), lbl);
                    ImGui::Dummy(ls);
                }
                for (int tier = 0; tier <= 5; ++tier)
                {
                    char tLbl[16];
                    snprintf(tLbl, sizeof tLbl, "T%d##wmr_%d", tier, tier);
                    const uint32_t bit = 1u << tier;
                    bool on = (mapOptions.mapRarityMask & bit) != 0;
                    if (tier > 0 && tier != 3) ImGui::SameLine();
                    if (ImGui::Checkbox(tLbl, &on))
                    {
                        if (on) mapOptions.mapRarityMask |= bit;
                        else mapOptions.mapRarityMask &= ~bit;
                        MapPins::SetOptions(mapOptions);
                    }
                }
                ImGui::Spacing();
                bool showAutoPins = mapOptions.mapShowAutoPins;
                if (ImGui::Checkbox(TR("Show Auto-Pins"), &showAutoPins))
                {
                    mapOptions.mapShowAutoPins = showAutoPins;
                    MapPins::SetOptions(mapOptions);
                }
                if (ImGui::BeginItemTooltip())
                {
                    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
                    ImGui::TextUnformatted(TR("Temporarily shows or hides automatic pins (chests, resources, creatures, collectibles) on the World Map without deleting them. Manual custom pins and the followed pin stay visible."));
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
                }
                if (ImGui::SmallButton(TR("Clear Auto Pins")))
                {
                    MapPins::ClearAutoPins();
                }
                if (ImGui::BeginItemTooltip())
                {
                    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
                    ImGui::TextUnformatted(TR("Permanently deletes all saved automatic pins from disk (keeps manual custom pins)."));
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
                }
                const ImVec2 panelPos = ImGui::GetWindowPos();
                const ImVec2 panelSize = ImGui::GetWindowSize();
                g_mapTypePanelRect = ImVec4(panelPos.x, panelPos.y, panelPos.x + panelSize.x, panelPos.y + panelSize.y);
            }
            ImGui::End();
            if (g_fontSmall) ImGui::PopFont();
            ImGui::PopStyleVar(4);
        }
        const Item* hoveredItem = nullptr;
        PinKind hoveredKind = PinKind::Custom;
        std::string hoveredName;
        float hoveredDistance = 0.0f;
        float hoverScore = FLT_MAX;
        float hoveredWorldX = 0.0f, hoveredWorldY = 0.0f, hoveredWorldZ = 0.0f;
        uint32_t hoveredPinId = 0;
        bool mapClickHandled = mapTypesPanelClick;

        auto project = [&](float x, float z) {
            return ImVec2(mapCenter.x + (x - map.mapOriginX) * pixelsPerMeter,
                          mapCenter.y - (z - map.mapOriginZ) * pixelsPerMeter);
        };
        auto drawMarker = [&](const Item* item, float x, float y, float z, PinKind kind, uint32_t pinId, bool followed,
                              const char* label, float distance) {
            const ImVec2 p = project(x, z);
            if (p.x < -26.0f || p.x > display.x + 26.0f || p.y < 132.0f || p.y > display.y - 72.0f) return;
            const float size = followed ? options.mapIconSize * 1.25f : options.mapIconSize;
            const ImVec2 a(p.x - size * 0.5f, p.y - size * 0.5f), b(p.x + size * 0.5f, p.y + size * 0.5f);
            const ImU32 accent = item ? TierColor(item->tier) : PinColor(kind, followed);
            const int alpha = static_cast<int>(std::clamp(options.mapIconAlpha, 0.35f, 1.0f) * 220.0f);
            markers->AddCircleFilled(p, size * 0.67f, IM_COL32(8, 9, 11, alpha), 24);
            markers->AddCircle(p, size * 0.67f, followed ? ImGui::ColorConvertFloat4ToU32(kGold) : accent, 24, (followed ? 2.2f : 1.4f) * g_scale);
            if (item)
            {
                DrawItemVisual(markers, a, b, Checklist::CategoryOf(*item), accent, item,
                               true, false, 4.0f, 0.98f, options.noSpoilers);
            }
            else
            {
                markers->AddCircleFilled(p, 4.0f * g_scale, accent, 16);
            }
            if (hasCursor)
            {
                const float dx = cursorX - p.x, dy = cursorY - p.y;
                const float score = dx * dx + dy * dy;
                const float hitRadius = std::max(15.0f, size * 0.75f) * g_scale;
                if (score <= hitRadius * hitRadius && score < hoverScore)
                {
                    hoverScore = score;
                    hoveredItem = item;
                    hoveredKind = kind;
                    hoveredName = item && options.noSpoilers && !Checklist::IsOwned(item->key)
                        ? "???" : (label ? label : "");
                    hoveredDistance = distance;
                    hoveredWorldX = x; hoveredWorldY = y; hoveredWorldZ = z;
                    hoveredPinId = pinId;
                    if (mapMouseClick && !mapClickHandled)
                    {
                        uint32_t targetId = pinId;
                        if (!targetId)
                            targetId = MapPins::AddPin(x, y, z, kind, item ? item->key : 0,
                                                       label ? label : TR("Map target"), "", 4.0f);
                        if (targetId) MapPins::FollowPin(targetId);
                        events::SetWorldMapPin(x, y, z, 0);
                        mapClickHandled = true;
                    }
                }
            }
        };

        static std::vector<MapPin> s_ovMapPins;
        static ULONGLONG s_ovPinsAt = 0;
        static uint64_t  s_ovPinsVer = 0;
        if (drawMapIcons)
        {
            const ULONGLONG nowPinsMs = GetTickCount64();
            const uint64_t curPinsVer = MapPins::Version();
            if (s_ovPinsAt == 0 || s_ovPinsVer != curPinsVer || (nowPinsMs - s_ovPinsAt) >= 250)
            {
                s_ovPinsAt = nowPinsMs;
                s_ovPinsVer = curPinsVer;
                s_ovMapPins = MapPins::Snapshot();
            }
        }
        const std::vector<MapPin>& pins = s_ovMapPins;
        if (drawMapIcons)
        {
            size_t visibleMarkers = 0;
            std::vector<MapOverlayUtil::MapPinCandidate> pinCands;
            pinCands.reserve(pins.size());
            for (size_t pi = 0; pi < pins.size(); ++pi)
            {
                const MapPin& pin = pins[pi];
                const bool followed = (options.followedPin != 0 && options.followedPin == pin.id);
                if (!MapOverlayUtil::ShouldShowWorldMapPin(pin.kind, followed, options.mapShowAutoPins)) continue;
                if (pin.itemKey && Checklist::IsOwned(pin.itemKey)) continue;
                if (!followed && pin.kind == PinKind::Chest && OpenedChests::IsOpened(pin.x, pin.y, pin.z)) continue;
                const float distance = std::hypot(pin.x - status.playerX, pin.z - status.playerZ);
                if (!followed && (!std::isfinite(distance) || distance > options.mapItemRadius)) continue;
                const Item* item = pin.itemKey ? ItemDb::Find(pin.itemKey) : nullptr;
                if (item && !followed)
                {
                    const int category = static_cast<int>(Checklist::CategoryOf(*item));
                    if (category < 0 || category >= static_cast<int>(ChecklistCat::Count) ||
                        (options.mapItemCategoryMask & (1u << category)) == 0) continue;
                    const int tier = std::clamp(item->tier, 0, 5);
                    if ((options.mapRarityMask & (1u << tier)) == 0) continue;
                }
                const ImVec2 p = project(pin.x, pin.z);
                if (p.x < -26.0f || p.x > display.x + 26.0f || p.y < 132.0f || p.y > display.y - 72.0f) continue;
                pinCands.push_back({ pi, pin.itemKey, pin.kind, followed, distance, p.x, p.y });
            }

            const std::vector<size_t> selectedPins = MapOverlayUtil::SelectWorldMapPins(
                std::move(pinCands), 14.0f * g_scale, static_cast<size_t>(std::max(0, options.mapIconLimit)));
            std::unordered_set<uint32_t> drawnPinKeys;
            drawnPinKeys.reserve(selectedPins.size());
            for (size_t pi : selectedPins)
            {
                const MapPin& pin = pins[pi];
                const Item* item = pin.itemKey ? ItemDb::Find(pin.itemKey) : nullptr;
                const float distance = std::hypot(pin.x - status.playerX, pin.z - status.playerZ);
                drawMarker(item, pin.x, pin.y, pin.z, pin.kind, pin.id, options.followedPin == pin.id,
                           item ? ItemDisplayName(item) : pin.name, distance);
                if (pin.itemKey) drawnPinKeys.insert(pin.itemKey);
                if (++visibleMarkers >= static_cast<size_t>(options.mapIconLimit)) break;
            }
            if (visibleMarkers < static_cast<size_t>(options.mapIconLimit))
            {
                for (const GameMapItemMarker& row : s_missing)
                {
                    if (drawnPinKeys.find(row.item->key) != drawnPinKeys.end()) continue;
                    const ImVec2 p = project(row.coord.x, row.coord.z);
                    if (p.x < -26.0f || p.x > display.x + 26.0f || p.y < 132.0f || p.y > display.y - 72.0f) continue;
                    drawMarker(row.item, row.coord.x, row.coord.y, row.coord.z, PinKind::Collectible, 0, false,
                               ItemDisplayName(row.item), row.distance);
                    if (++visibleMarkers >= static_cast<size_t>(options.mapIconLimit)) break;
                }
            }
        }

        static bool s_tooltipActive = false;
        static uint32_t s_tooltipKey = 0;
        static PinKind s_tooltipKind = PinKind::Custom;
        static std::string s_tooltipName;
        static float s_tooltipDistance = 0.0f;
        static float s_tooltipWorldX = 0.0f, s_tooltipWorldY = 0.0f, s_tooltipWorldZ = 0.0f;
        static ImVec2 s_tooltipPos(0.0f, 0.0f);
        const float tooltipW = std::min(340.0f * g_scale, display.x - 24.0f);
        const bool tooltipIsItem = (hoveredItem != nullptr) || (s_tooltipActive && s_tooltipKey != 0);
        const bool tooltipIsChest = !tooltipIsItem &&
            ((!hoveredName.empty() && hoveredKind == PinKind::Chest) ||
             (hoveredName.empty() && s_tooltipActive && s_tooltipKind == PinKind::Chest));
        const float tooltipH = tooltipIsItem ? (142.0f * g_scale)
                             : (tooltipIsChest ? (134.0f * g_scale) : (104.0f * g_scale));
        if (hasCursor && (hoveredItem || !hoveredName.empty()))
        {
            s_tooltipActive = true;
            s_tooltipKey = hoveredItem ? hoveredItem->key : 0;
            s_tooltipKind = hoveredKind;
            s_tooltipName = hoveredName;
            s_tooltipDistance = hoveredDistance;
            s_tooltipWorldX = hoveredWorldX; s_tooltipWorldY = hoveredWorldY; s_tooltipWorldZ = hoveredWorldZ;
            s_tooltipPos = ImVec2(cursorX + 18.0f * g_scale, cursorY + 18.0f * g_scale);
            if (s_tooltipPos.x + tooltipW > display.x - 8.0f * g_scale) s_tooltipPos.x = cursorX - tooltipW - 18.0f * g_scale;
            if (s_tooltipPos.y + tooltipH > display.y - 8.0f * g_scale) s_tooltipPos.y = cursorY - tooltipH - 18.0f * g_scale;
            s_tooltipPos.x = std::clamp(s_tooltipPos.x, 8.0f * g_scale, display.x - tooltipW - 8.0f * g_scale);
            s_tooltipPos.y = std::clamp(s_tooltipPos.y, 8.0f * g_scale, display.y - tooltipH - 8.0f * g_scale);
        }
        // The tooltip is offset from the marker, so the cursor must leave the
        // marker before it can reach the card. Keep it alive across that gap;
        // otherwise it disappears just before the cursor enters the button.
        else if (s_tooltipActive && hasCursor && cursorX >= s_tooltipPos.x - 48.0f * g_scale && cursorX <= s_tooltipPos.x + tooltipW + 48.0f * g_scale &&
                 cursorY >= s_tooltipPos.y - 48.0f * g_scale && cursorY <= s_tooltipPos.y + tooltipH + 48.0f * g_scale)
        {
            hoveredItem = s_tooltipKey ? ItemDb::Find(s_tooltipKey) : nullptr;
            hoveredKind = s_tooltipKind;
            hoveredName = s_tooltipName;
            hoveredDistance = s_tooltipDistance;
            hoveredWorldX = s_tooltipWorldX; hoveredWorldY = s_tooltipWorldY; hoveredWorldZ = s_tooltipWorldZ;
        }
        else
        {
            s_tooltipActive = false;
        }

        if (hasCursor && (hoveredItem || !hoveredName.empty()))
        {
            const float tipW = tooltipW;
            const float tipH = tooltipH;
            const ImVec2 tipPos = s_tooltipPos;
            ImDrawList* tip = ImGui::GetForegroundDrawList();
            const ImVec2 tipEnd(tipPos.x + tipW, tipPos.y + tipH);
            const ImU32 tierColor = hoveredItem ? TierColor(hoveredItem->tier) : IM_COL32(190, 153, 85, 230);
            tip->AddRectFilled(tipPos, tipEnd,
                               IM_COL32(22, 25, 31, 248), // Tokens::kElevatedBg (#16191F)
                               6.0f * g_scale);
            tip->AddRect(tipPos, tipEnd, tierColor, 6.0f * g_scale, 0, 1.4f * g_scale);
            if (hoveredItem)
                tip->AddRectFilled(tipPos, ImVec2(tipPos.x + 4.0f * g_scale, tipEnd.y), tierColor, 3.0f * g_scale);
            const float iconSize = 48.0f * g_scale;
            const ImVec2 iconMin(tipPos.x + 9.0f * g_scale, tipPos.y + 12.0f * g_scale);
            const ImVec2 iconMax(iconMin.x + iconSize, iconMin.y + iconSize);
            if (hoveredItem)
            {
                const ImU32 color = TierColor(hoveredItem->tier);
                tip->AddRectFilled(iconMin, iconMax, IM_COL32(7, 8, 10, 255), 4.0f * g_scale);
                DrawItemVisual(tip, iconMin, iconMax, Checklist::CategoryOf(*hoveredItem), color, hoveredItem,
                               true, false, 3.0f, 1.0f, options.noSpoilers);
            }
            else
            {
                tip->AddCircleFilled(ImVec2(iconMin.x + iconSize * 0.5f, iconMin.y + iconSize * 0.5f),
                                     7.0f * g_scale, ImGui::ColorConvertFloat4ToU32(kGold), 20);
            }
            const char* title = hoveredName.empty() ? TR(MapPins::KindName(hoveredKind)) : hoveredName.c_str();
            const float textX = iconMax.x + 10.0f * g_scale;
            const float textMaxW = std::max(40.0f * g_scale, (tipEnd.x - 7.0f * g_scale) - textX);
            ImFont* tipFont = ImGui::GetFont();
            const float tipSize = ImGui::GetFontSize();
            char titleFit[256];
            FitCardLabelBuf(tipFont, tipSize, title, textMaxW, titleFit, sizeof titleFit);
            tip->PushClipRect(ImVec2(textX, tipPos.y + 6.0f * g_scale), ImVec2(tipEnd.x - 7.0f * g_scale, tipEnd.y - 5.0f * g_scale), true);
            AddTextShadowed(tip, tipFont, tipSize, ImVec2(textX, tipPos.y + 12.0f * g_scale), ImGui::ColorConvertFloat4ToU32(kText), titleFit);
            const char* kindLabel = hoveredItem
                ? TR(Checklist::CategoryName(Checklist::CategoryOf(*hoveredItem)))
                : TR(MapPins::KindName(hoveredKind));
            char kindAndTier[128], kindFit[160];
            if (hoveredItem)
                snprintf(kindAndTier, sizeof kindAndTier, "%s  \xC2\xB7  %s", kindLabel, TR(TierNameKey(hoveredItem->tier)));
            else
                snprintf(kindAndTier, sizeof kindAndTier, "%s", kindLabel);
            FitCardLabelBuf(tipFont, tipSize, kindAndTier, textMaxW, kindFit, sizeof kindFit);
            AddTextShadowed(tip, tipFont, tipSize, ImVec2(textX, tipPos.y + 34.0f * g_scale), ImGui::ColorConvertFloat4ToU32(kTextDim), kindFit);
            char distanceLabel[32];
            snprintf(distanceLabel, sizeof distanceLabel, "%.0f m", hoveredDistance);
            AddTextShadowed(tip, tipFont, tipSize, ImVec2(textX, tipPos.y + 54.0f * g_scale), ImGui::ColorConvertFloat4ToU32(kGold), distanceLabel);
            if (hoveredItem)
            {
                const std::string& rawSources = Checklist::SourcesOf(hoveredItem->key);
                std::string source = MapOverlayUtil::SelectTooltipSourceSegment(
                    rawSources,
                    hoveredItem->name.c_str(),
                    Checklist::PtBrName(hoveredItem->key).c_str(),
                    ItemDisplayName(hoveredItem));
                if (source.compare(0, 8, "Missao: ") == 0)
                {
                    std::string qBody = LocPack::TranslateQuestList(source.substr(8));
                    if (qBody == source.substr(8) && IsPtLang())
                        qBody = Checklist::TranslateQuestListPtBr(source.substr(8));
                    source = (IsPtLang() ? "Miss\xC3\xA3o: " : "Quest: ") + qBody;
                }
                else if (source.compare(0, 10, "Dropa de: ") == 0)
                {
                    source = (IsPtLang() ? "Dropa de: " : "Drop: ") + LocPack::TranslateEnemyList(source.substr(10));
                }
                if (source.empty()) source = TR("Source not listed");
                char sourceRaw[256], sourceFit[320];
                snprintf(sourceRaw, sizeof sourceRaw, "%s %s", TR("Source:"), source.c_str());
                FitCardLabelBuf(tipFont, tipSize, sourceRaw, textMaxW, sourceFit, sizeof sourceFit);
                AddTextShadowed(tip, tipFont, tipSize, ImVec2(textX, tipPos.y + 73.0f * g_scale), ImGui::ColorConvertFloat4ToU32(kTextDim), sourceFit);
                tip->PopClipRect();

                const ImVec2 buttonMin(textX, tipPos.y + 99.0f * g_scale);
                const ImVec2 buttonMax(tipEnd.x - 9.0f * g_scale, tipPos.y + 130.0f * g_scale);
                const bool alreadyGoal = IsWishlisted(hoveredItem->key);
                const bool buttonHover = hasCursor && cursorX >= buttonMin.x && cursorX <= buttonMax.x &&
                                         cursorY >= buttonMin.y && cursorY <= buttonMax.y;
                tip->AddRectFilled(buttonMin, buttonMax,
                    alreadyGoal ? IM_COL32(42, 70, 52, 235) : (buttonHover ? IM_COL32(126, 40, 42, 250) : IM_COL32(78, 31, 34, 245)),
                    4.0f * g_scale);
                tip->AddRect(buttonMin, buttonMax, tierColor, 4.0f * g_scale, 0, 1.0f * g_scale);
                const char* buttonLabel = alreadyGoal ? TR("Already in goals") : TR("Add to goals");
                char btnFit[128];
                FitCardLabelBuf(tipFont, tipSize, buttonLabel, std::max(24.0f * g_scale, (buttonMax.x - buttonMin.x) - 16.0f * g_scale), btnFit, sizeof btnFit);
                const ImVec2 buttonText = tipFont->CalcTextSizeA(tipSize, FLT_MAX, 0.0f, btnFit);
                AddTextShadowed(tip, tipFont, tipSize,
                                ImVec2(buttonMin.x + 8.0f * g_scale, buttonMin.y + (buttonMax.y - buttonMin.y - buttonText.y) * 0.5f),
                                ImGui::ColorConvertFloat4ToU32(kText), btnFit);
                if (buttonHover && mapMouseClick && !alreadyGoal)
                {
                    if (AddWishlistGoal(hoveredItem->key, 1))
                    {
                        char notice[320];
                        snprintf(notice, sizeof notice, TR("Added to goals: %s"), hoveredName.c_str());
                        State::Get().Notify(notice, 2200);
                    }
                    mapClickHandled = true;
                }
            }
            else
            {
                char destHintFit[160];
                FitCardLabelBuf(tipFont, tipSize, TR("Click to set game destination"), textMaxW, destHintFit, sizeof destHintFit);
                AddTextShadowed(tip, tipFont, tipSize, ImVec2(textX, tipPos.y + 74.0f * g_scale), ImGui::ColorConvertFloat4ToU32(kTextDim), destHintFit);
                tip->PopClipRect();
                if (hoveredKind == PinKind::Chest)
                {
                    const ImVec2 buttonMin(textX, tipPos.y + 98.0f * g_scale);
                    const ImVec2 buttonMax(tipEnd.x - 9.0f * g_scale, tipPos.y + 126.0f * g_scale);
                    const bool buttonHover = hasCursor && cursorX >= buttonMin.x && cursorX <= buttonMax.x &&
                                             cursorY >= buttonMin.y && cursorY <= buttonMax.y;
                    tip->AddRectFilled(buttonMin, buttonMax,
                        buttonHover ? IM_COL32(126, 40, 42, 250) : IM_COL32(78, 31, 34, 245), 4.0f * g_scale);
                    tip->AddRect(buttonMin, buttonMax, tierColor, 4.0f * g_scale, 0, 1.0f * g_scale);
                    const char* buttonLabel = TR("Mark chest opened");
                    char btnFit[128];
                    FitCardLabelBuf(tipFont, tipSize, buttonLabel, std::max(24.0f * g_scale, (buttonMax.x - buttonMin.x) - 16.0f * g_scale), btnFit, sizeof btnFit);
                    const ImVec2 buttonText = tipFont->CalcTextSizeA(tipSize, FLT_MAX, 0.0f, btnFit);
                    AddTextShadowed(tip, tipFont, tipSize,
                                    ImVec2(buttonMin.x + 8.0f * g_scale, buttonMin.y + (buttonMax.y - buttonMin.y - buttonText.y) * 0.5f),
                                    ImGui::ColorConvertFloat4ToU32(kText), btnFit);
                    if (buttonHover && mapMouseClick)
                    {
                        OpenedChests::MarkOpened(hoveredWorldX, hoveredWorldY, hoveredWorldZ, 0, hoveredName.c_str());
                        mapClickHandled = true;
                    }
                }
            }
        }
    }

    static void PollPersonalMilestones(const RadarOptions& options)
    {
        static DWORD s_nextCheck = 0;
        static bool s_initialized = false;
        static std::vector<bool> s_previousCategories(static_cast<size_t>(ChecklistCat::Count), false);
        static std::unordered_set<std::string> s_previousSets;
        const DWORD now = GetTickCount();
        if (static_cast<LONG>(now - s_nextCheck) < 0) return;
        s_nextCheck = now + 2500;
        if (!options.milestoneAlerts)
        {
            s_initialized = false;
            s_previousSets.clear();
            std::fill(s_previousCategories.begin(), s_previousCategories.end(), false);
            return;
        }
        if (Checklist::Catalog().empty()) return;

        static ChecklistStats s_ovCachedStats{};
        static uint64_t s_ovCachedStatsVer = 0;
        const uint64_t ovChkVer = Checklist::Version();
        if (s_ovCachedStatsVer != ovChkVer)
        {
            s_ovCachedStats = Checklist::ComputeStats();
            s_ovCachedStatsVer = ovChkVer;
        }
        const ChecklistStats& stats = s_ovCachedStats;
        std::vector<bool> completedCategories(static_cast<size_t>(ChecklistCat::Count), false);
        for (int i = 0; i < static_cast<int>(ChecklistCat::Count); ++i)
            completedCategories[static_cast<size_t>(i)] = stats.catTotal[i] > 0 && stats.catOwned[i] >= stats.catTotal[i];

        std::unordered_set<std::string> completedSets;
        std::vector<std::string> newlyCompleted;
        for (const Checklist::ItemSetEntry& set : Checklist::ItemSets())
        {
            if (set.setKey.empty() || set.itemKeys.empty()) continue;
            bool complete = true;
            for (uint32_t key : set.itemKeys)
            {
                if (!Checklist::IsOwned(key)) { complete = false; break; }
            }
            if (!complete) continue;
            completedSets.insert(set.setKey);
            if (s_initialized && options.milestoneAlerts && s_previousSets.find(set.setKey) == s_previousSets.end())
                newlyCompleted.push_back(SetDisplayName(set));
        }

        if (s_initialized && options.milestoneAlerts)
        {
            for (int i = 0; i < static_cast<int>(ChecklistCat::Count); ++i)
            {
                if (completedCategories[static_cast<size_t>(i)] && !s_previousCategories[static_cast<size_t>(i)])
                    newlyCompleted.emplace_back(TR(Checklist::CategoryName(static_cast<ChecklistCat>(i))));
            }
        }
        s_previousCategories = std::move(completedCategories);
        s_previousSets = std::move(completedSets);
        if (!s_initialized) { s_initialized = true; return; }
        if (!options.milestoneAlerts || newlyCompleted.empty()) return;

        char notice[320];
        if (newlyCompleted.size() == 1)
            snprintf(notice, sizeof notice, TR("Personal milestone completed: %s"), newlyCompleted.front().c_str());
        else
            snprintf(notice, sizeof notice, TR("%d personal milestones completed; first: %s"),
                     static_cast<int>(newlyCompleted.size()), newlyCompleted.front().c_str());
        State::Get().Notify(notice, 4200);
    }

    static void DrawLootTicker(bool avoidPopIn)
    {
        if (s_lootTicker.empty())
            return;

        const DWORD now = GetTickCount();
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        const float marginX = 22.0f * g_scale;
        float bottomY = disp.y - (s_lastToastBR ? (112.0f * g_scale) : (22.0f * g_scale));
        if (avoidPopIn && s_popState.active && !s_popState.items.empty())
        {
            const float popH = 38.0f * g_scale + static_cast<float>(s_popState.items.size()) * (78.0f * g_scale) + 14.0f * g_scale;
            bottomY -= popH + 12.0f * g_scale;
        }

        ImDrawList* dl = ImGui::GetForegroundDrawList();
        ImFont* font = ImGui::GetFont();
        const float fontSize = ImGui::GetFontSize();
        const float rowH = 34.0f * g_scale;
        const float gapY = 5.0f * g_scale;
        const float padX = 10.0f * g_scale;
        const float iconSz = 20.0f * g_scale;
        const float iconGap = 7.0f * g_scale;

        float curBottom = bottomY;
        for (int i = static_cast<int>(s_lootTicker.size()) - 1; i >= 0; --i)
        {
            const LootTickerItem& item = s_lootTicker[static_cast<size_t>(i)];
            const LONG rem = static_cast<LONG>(item.expiresAt - now);
            if (rem <= 0) continue;
            const float alpha = (rem < 500) ? std::clamp(static_cast<float>(rem) / 500.0f, 0.0f, 1.0f) : 1.0f;

            char qtyBuf[32];
            snprintf(qtyBuf, sizeof qtyBuf, " x%lld", static_cast<long long>(item.count));
            char goalBuf[32] = "";
            if (item.hasGoal)
                snprintf(goalBuf, sizeof goalBuf, " [%d/%d]", item.goalHave, item.goalNeed);

            const Item* liveIt = ItemDb::Find(item.itemKey);
            const char* liveDisp = liveIt ? ItemDisplayName(liveIt) : nullptr;
            const char* displayName = (liveDisp && *liveDisp) ? liveDisp : item.name.c_str();

            const ImTextureID tex = IconsGet(item.itemKey);
            const ImVec2 nameSz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, displayName);
            const ImVec2 qtySz  = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, qtyBuf);
            const ImVec2 goalSz = item.hasGoal ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, goalBuf) : ImVec2(0.0f, 0.0f);

            const float suffixW = qtySz.x + (item.hasGoal ? (4.0f * g_scale + goalSz.x) : 0.0f);
            const float contentW = (tex ? (iconSz + iconGap) : 0.0f) + nameSz.x + suffixW;
            const float boxW = std::min(disp.x * 0.45f, contentW + padX * 2.0f + 4.0f * g_scale);
            const ImVec2 p1(disp.x - marginX, curBottom);
            const ImVec2 p0(p1.x - boxW, p1.y - rowH);

            const ImU32 tierCol = TierColor(item.tier);
            const ImU32 tierAlpha = (tierCol & 0x00FFFFFFu) | (static_cast<ImU32>(255.0f * alpha) << 24);
            const ImU32 bgCol = IM_COL32(14, 15, 17, static_cast<int>(232 * alpha));
            const ImU32 rimCol = IM_COL32(134, 118, 91, static_cast<int>(135 * alpha));

            dl->AddRectFilled(p0, p1, bgCol, 6.0f * g_scale);
            dl->AddRect(p0, p1, rimCol, 6.0f * g_scale, 0, 1.0f * g_scale);
            dl->AddRectFilled(ImVec2(p0.x + 2.0f * g_scale, p0.y + 5.0f * g_scale),
                              ImVec2(p0.x + 5.0f * g_scale, p1.y - 5.0f * g_scale),
                              tierAlpha, 1.5f * g_scale);

            float x = p0.x + padX + 3.0f * g_scale;
            if (tex)
            {
                const float iy = p0.y + (rowH - iconSz) * 0.5f;
                dl->AddImage(tex, ImVec2(x, iy), ImVec2(x + iconSz, iy + iconSz),
                             ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, static_cast<int>(255 * alpha)));
                x += iconSz + iconGap;
            }

            const float textRight = p1.x - padX;
            const float maxNameW = std::max(24.0f * g_scale, textRight - x - suffixW);
            char fittedName[256];
            FitCardLabelBuf(font, fontSize, displayName, maxNameW, fittedName, sizeof fittedName);
            const ImVec2 fittedNameSz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, fittedName);
            const float textY = p0.y + (rowH - fittedNameSz.y) * 0.5f;

            dl->PushClipRect(ImVec2(x - 2.0f * g_scale, p0.y), ImVec2(textRight + 2.0f * g_scale, p1.y), true);
            AddTextShadowed(dl, font, fontSize, ImVec2(x, textY), tierAlpha, fittedName);
            x += fittedNameSz.x;
            AddTextShadowed(dl, font, fontSize, ImVec2(x, textY), IM_COL32(236, 232, 224, static_cast<int>(235 * alpha)), qtyBuf);
            x += qtySz.x;
            if (item.hasGoal)
            {
                const ImU32 goalCol = (item.goalHave >= item.goalNeed)
                    ? IM_COL32(158, 230, 184, static_cast<int>(245 * alpha))
                    : IM_COL32(232, 198, 122, static_cast<int>(245 * alpha));
                AddTextShadowed(dl, font, fontSize, ImVec2(x + 4.0f * g_scale, textY), goalCol, goalBuf);
            }
            dl->PopClipRect();

            curBottom = p0.y - gapY;
            if (curBottom < 24.0f * g_scale) break;
        }
    }

    static void DrawStorageOverlay()
    {
        static bool   s_withdrawMode = false;
        static ImVec2 s_lastDisplay(0.0f, 0.0f);
        static bool   s_hasLiveGeom = false;
        static bool   s_geomDirty   = false;
        static ImVec2 s_livePos(0.0f, 0.0f);
        static ImVec2 s_liveSize(0.0f, 0.0f);
        static ImVec2 s_dragStartMouse(0.0f, 0.0f);
        static ImVec2 s_dragStartWinPos(0.0f, 0.0f);
        static bool   s_headerDragging = false;

        const ml::game::StorageSnapshot stor = ml::game::ReadStorageSnapshot();
        if (!stor.personalOpen)
        {
            s_withdrawMode = false;
            s_headerDragging = false;
            s_hasLiveGeom = false;
            s_geomDirty = false;
            g_storagePanelRect = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
            return;
        }

        const ImVec2 display = ImGui::GetIO().DisplaySize;
        if (display.x <= 1.0f || display.y <= 1.0f)
        {
            g_storagePanelRect = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
            return;
        }

        RadarOptions opt = MapPins::GetOptions();
        const MapOverlayUtil::StoragePanelRect target = MapOverlayUtil::ComputeStoragePanelRect(
            display.x, display.y, g_scale,
            opt.storagePosX, opt.storagePosY, opt.storageSizeW, opt.storageSizeH);

        const float margin = 8.0f;
        const float maxW = std::max(1.0f, display.x - 2.0f * margin);
        const float maxH = std::max(1.0f, display.y - 2.0f * margin);
        const float minW = std::min(160.0f * g_scale, maxW);
        const float minH = std::min(180.0f * g_scale, maxH);

        const bool displayChanged = (fabsf(display.x - s_lastDisplay.x) > 1.0f || fabsf(display.y - s_lastDisplay.y) > 1.0f);
        const bool forceApply = g_storageResetPending || displayChanged;
        const ImGuiCond cond = forceApply ? ImGuiCond_Always : ImGuiCond_Appearing;
        s_lastDisplay = display;
        if (g_storageResetPending)
        {
            g_storageResetPending = false;
            s_hasLiveGeom = false;
            s_geomDirty = false;
        }

        ImGui::SetNextWindowSizeConstraints(ImVec2(minW, minH), ImVec2(maxW, maxH));
        ImGui::SetNextWindowPos(ImVec2(target.x, target.y), cond, ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(target.w, target.h), cond);
        ImGui::SetNextWindowBgAlpha(0.92f);

        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f * g_scale);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * g_scale, 8.0f * g_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f * g_scale, 3.0f * g_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f * g_scale, 4.0f * g_scale));
        ImGui::PushStyleColor(ImGuiCol_ResizeGrip,        ImVec4(0.84f, 0.72f, 0.45f, 0.42f));
        ImGui::PushStyleColor(ImGuiCol_ResizeGripHovered, ImVec4(0.92f, 0.80f, 0.52f, 0.78f));
        ImGui::PushStyleColor(ImGuiCol_ResizeGripActive,  ImVec4(1.00f, 0.86f, 0.56f, 0.96f));
        if (g_fontSmall) ImGui::PushFont(g_fontSmall);

        // Allow moving and resizing (do not use NoDecoration, which bundles NoResize).
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;

        if (ImGui::Begin("##personal_storage_deposit", nullptr, flags))
        {
            // Compact drag header bar so dragging is obvious and never conflicts with mode toggle buttons.
            {
                const float dragW = std::max(40.0f, ImGui::GetContentRegionAvail().x);
                const float dragH = 16.0f * g_scale;
                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const ImVec2 p1(p0.x + dragW, p0.y + dragH);
                ImGui::InvisibleButton("##storage_drag_hdr", ImVec2(dragW, dragH));
                const bool hdrHov = ImGui::IsItemHovered();
                const bool hdrAct = ImGui::IsItemActive();
                if (ImGui::IsItemActivated())
                {
                    s_headerDragging = true;
                    s_dragStartMouse = ImGui::GetIO().MousePos;
                    s_dragStartWinPos = ImGui::GetWindowPos();
                }
                if (s_headerDragging)
                {
                    if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                    {
                        const ImVec2 mp = ImGui::GetIO().MousePos;
                        const ImVec2 ws = ImGui::GetWindowSize();
                        const float nx = std::clamp(s_dragStartWinPos.x + (mp.x - s_dragStartMouse.x), margin, std::max(margin, display.x - ws.x - margin));
                        const float ny = std::clamp(s_dragStartWinPos.y + (mp.y - s_dragStartMouse.y), margin, std::max(margin, display.y - ws.y - margin));
                        ImGui::SetWindowPos(ImVec2(nx, ny));
                    }
                    else
                    {
                        s_headerDragging = false;
                    }
                }
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImU32 bgCol = hdrAct ? IM_COL32(62, 50, 28, 210)
                                  : hdrHov ? IM_COL32(46, 38, 22, 185)
                                           : IM_COL32(28, 25, 20, 140);
                dl->AddRectFilled(p0, p1, bgCol, 3.0f * g_scale);
                const ImU32 gripCol = (hdrHov || hdrAct) ? IM_COL32(236, 206, 138, 240) : IM_COL32(180, 158, 112, 170);
                const float gx0 = p0.x + 6.0f * g_scale;
                const float cy = (p0.y + p1.y) * 0.5f;
                for (int i = 0; i < 3; ++i)
                {
                    const float gx = gx0 + i * 4.0f * g_scale;
                    dl->AddCircleFilled(ImVec2(gx, cy - 2.2f * g_scale), 1.1f * g_scale, gripCol);
                    dl->AddCircleFilled(ImVec2(gx, cy + 2.2f * g_scale), 1.1f * g_scale, gripCol);
                }
                const char* dragTitle = TR("Personal Storage");
                const ImVec2 ts = ImGui::CalcTextSize(dragTitle);
                const float tx = std::max(gx0 + 14.0f * g_scale, p0.x + (dragW - ts.x) * 0.5f);
                dl->AddText(ImVec2(tx, cy - ts.y * 0.5f), gripCol, dragTitle);
                if (hdrHov && !hdrAct)
                {
                    ImGui::BeginTooltip();
                    ImGui::TextUnformatted(TR("Drag to move · Resize from corner"));
                    ImGui::EndTooltip();
                }
            }

            const ml::events::StorageDepositStatus dep = ml::events::GetStorageDepositStatus();
            const ml::events::StorageBagSummary bag = ml::events::GetStorageBagSummary();
            if (bag.valid && !bag.canWithdraw) s_withdrawMode = false;

            const float hdrW = std::max(40.0f, ImGui::GetContentRegionAvail().x);
            const char* hdrLabel = s_withdrawMode ? TR("Store in Bag") : TR("Store in Chest");
            const bool canToggle = !dep.active && (!bag.valid || bag.canWithdraw || s_withdrawMode);

            char hdrBtn[128];
            snprintf(hdrBtn, sizeof hdrBtn, "%s##storage_mode_toggle", hdrLabel);
            ImGui::PushStyleColor(ImGuiCol_Button,
                s_withdrawMode ? ImVec4(0.14f, 0.27f, 0.34f, 0.90f) : ImVec4(0.24f, 0.19f, 0.11f, 0.90f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                s_withdrawMode ? ImVec4(0.20f, 0.38f, 0.48f, 0.95f) : ImVec4(0.36f, 0.28f, 0.15f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                s_withdrawMode ? ImVec4(0.25f, 0.46f, 0.56f, 1.00f) : ImVec4(0.45f, 0.35f, 0.18f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_Text, s_withdrawMode ? ImVec4(0.65f, 0.92f, 1.00f, 1.0f) : kGold);
            if (!canToggle) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.55f);
            if (ImGui::Button(hdrBtn, ImVec2(hdrW, 0.0f)) && canToggle)
                s_withdrawMode = !s_withdrawMode;
            if (!canToggle) ImGui::PopStyleVar();
            ImGui::PopStyleColor(4);

            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            {
                ImGui::BeginTooltip();
                ImGui::Text("%s", s_withdrawMode ? TR("Click to switch to: Store in Chest")
                                                 : TR("Click to switch to: Store in Bag"));
                ImGui::EndTooltip();
            }

            if (dep.active)
            {
                const char* subNm = TR(Checklist::SubCategoryName(static_cast<ChecklistCat>(dep.cat), dep.sub));
                ImGui::TextColored(kGold, "%s: %s (%d)",
                                   dep.fromChest ? TR("Withdrawing...") : TR("Storing..."), subNm, dep.moved);
            }
            else if (dep.completedSeq != 0)
            {
                if (dep.lastMoved > 0)
                {
                    char msg[128];
                    snprintf(msg, sizeof msg,
                             dep.lastFromChest ? TR("%d item(s) moved to bag") : TR("%d item(s) stored"),
                             dep.lastMoved);
                    ImGui::TextColored(kGoodText, "%s", msg);
                }
                else if (dep.lastFailed > 0 || dep.lastCompletedErr != 0)
                {
                    ImGui::TextColored(kDanger, "%s",
                                       dep.lastFromChest ? TR("Bag full or item rejected")
                                                         : TR("Storage full or item rejected"));
                }
                else
                {
                    ImGui::TextColored(kMuted, "%s", TR("No transferable items"));
                }
                if (dep.lastFromChest)
                {
                    if (dep.lastSkippedLocked > 0)
                    {
                        char sk[128];
                        snprintf(sk, sizeof sk, TR("Locked (kept in chest): %d"), dep.lastSkippedLocked);
                        ImGui::TextColored(kMuted, "%s", sk);
                    }
                }
                else if (dep.lastSkippedKey > 0 || dep.lastSkippedLocked > 0)
                {
                    char sk[128];
                    snprintf(sk, sizeof sk, TR("Kept in bag: %d key, %d locked"), dep.lastSkippedKey, dep.lastSkippedLocked);
                    ImGui::TextColored(kMuted, "%s", sk);
                }
            }
            else
            {
                ImGui::TextDisabled("%s",
                                    s_withdrawMode ? TR("Locked items stay in chest")
                                                   : TR("Key items & locked stay in bag"));
            }

            ImGui::Separator();

            if (ImGui::BeginChild("##storage_subcat_list", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None))
            {
                const float btnW = std::max(40.0f, ImGui::GetContentRegionAvail().x);
                for (int ci = 0; ci < static_cast<int>(ChecklistCat::Count); ++ci)
                {
                    const ChecklistCat cat = static_cast<ChecklistCat>(ci);
                    const int subCount = Checklist::SubCategoryCount(cat);
                    if (subCount <= 0) continue;

                    ImGui::TextColored(kGold, "%s", TR(Checklist::CategoryName(cat)));

                    for (int sub = 0; sub < subCount; ++sub)
                    {
                        const ml::events::StorageSubcatCount cnt = (bag.valid && ci < 16 && sub < 8)
                            ? (s_withdrawMode ? bag.chestCounts[ci][sub] : bag.counts[ci][sub])
                            : ml::events::StorageSubcatCount{};
                        const char* subLabel = TR(Checklist::SubCategoryName(cat, sub));
                        char btnBuf[160];
                        snprintf(btnBuf, sizeof btnBuf, "%s (%u)##st_%d_%d",
                                 subLabel, static_cast<unsigned>(cnt.transferable), ci, sub);

                        const bool canPress = !dep.active && cnt.transferable > 0;
                        if (!canPress)
                        {
                            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.45f);
                        }
                        if (ImGui::Button(btnBuf, ImVec2(btnW, 0.0f)) && canPress)
                        {
                            ml::events::RequestDepositSubcategory(ci, sub, s_withdrawMode);
                        }
                        if (!canPress)
                        {
                            ImGui::PopStyleVar();
                        }
                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        {
                            ImGui::BeginTooltip();
                            ImGui::Text("%s > %s", TR(Checklist::CategoryName(cat)), subLabel);
                            if (s_withdrawMode)
                            {
                                ImGui::Text(TR("Ready to move to bag: %u"), static_cast<unsigned>(cnt.transferable));
                                if (cnt.locked > 0)
                                    ImGui::TextColored(kGold, TR("Locked (stay in chest): %u"), static_cast<unsigned>(cnt.locked));
                            }
                            else
                            {
                                ImGui::Text(TR("Ready to store: %u"), static_cast<unsigned>(cnt.transferable));
                                if (cnt.locked > 0)
                                    ImGui::TextColored(kGold, TR("Locked (stay in bag): %u"), static_cast<unsigned>(cnt.locked));
                                if (cnt.keyProtected > 0)
                                    ImGui::TextColored(kGoodText, TR("Key items (stay in bag): %u"), static_cast<unsigned>(cnt.keyProtected));
                            }
                            ImGui::EndTooltip();
                        }
                    }
                    ImGui::Spacing();
                }
            }
            ImGui::EndChild();

            ImVec2 winPos = ImGui::GetWindowPos();
            ImVec2 winSize = ImGui::GetWindowSize();
            const float clampedX = std::clamp(winPos.x, margin, std::max(margin, display.x - winSize.x - margin));
            const float clampedY = std::clamp(winPos.y, margin, std::max(margin, display.y - winSize.y - margin));
            if (fabsf(clampedX - winPos.x) > 0.5f || fabsf(clampedY - winPos.y) > 0.5f)
            {
                winPos = ImVec2(clampedX, clampedY);
                ImGui::SetWindowPos(winPos);
            }
            g_storagePanelRect = ImVec4(winPos.x, winPos.y, winPos.x + winSize.x, winPos.y + winSize.y);

            // Persist geometry back to RadarOptions only after drag/resize finishes (no per-frame writes).
            if (!s_hasLiveGeom || forceApply)
            {
                s_livePos = winPos;
                s_liveSize = winSize;
                s_hasLiveGeom = true;
            }
            else if (fabsf(winPos.x - s_livePos.x) > 1.0f || fabsf(winPos.y - s_livePos.y) > 1.0f ||
                     fabsf(winSize.x - s_liveSize.x) > 1.0f || fabsf(winSize.y - s_liveSize.y) > 1.0f)
            {
                s_livePos = winPos;
                s_liveSize = winSize;
                s_geomDirty = true;
            }
            if (s_geomDirty && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
            {
                float nx = -1.0f, ny = -1.0f, nw = -1.0f, nh = -1.0f;
                MapOverlayUtil::NormalizeStoragePanelRect(display.x, display.y,
                                                          winPos.x, winPos.y, winSize.x, winSize.y,
                                                          nx, ny, nw, nh);
                if (fabsf(nx - opt.storagePosX) > 0.0005f || fabsf(ny - opt.storagePosY) > 0.0005f ||
                    fabsf(nw - opt.storageSizeW) > 0.0005f || fabsf(nh - opt.storageSizeH) > 0.0005f)
                {
                    opt.storagePosX  = nx;
                    opt.storagePosY  = ny;
                    opt.storageSizeW = nw;
                    opt.storageSizeH = nh;
                    MapPins::SetOptions(opt);
                }
                s_geomDirty = false;
            }
        }
        ImGui::End();

        if (g_fontSmall) ImGui::PopFont();
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar(4);
    }

    static float MapAnalogAxis(SHORT raw, SHORT deadzone, SHORT maxVal)
    {
        if (raw <= deadzone) return 0.0f;
        const float span = static_cast<float>(maxVal - deadzone);
        if (span <= 0.0f) return 0.0f;
        return std::clamp(static_cast<float>(raw - deadzone) / span, 0.0f, 1.0f);
    }

    static void ReleaseGamepadKeys(ImGuiIO& io)
    {
        io.AddKeyEvent(ImGuiKey_GamepadDpadLeft,  false);
        io.AddKeyEvent(ImGuiKey_GamepadDpadRight, false);
        io.AddKeyEvent(ImGuiKey_GamepadDpadUp,    false);
        io.AddKeyEvent(ImGuiKey_GamepadDpadDown,  false);
        io.AddKeyEvent(ImGuiKey_GamepadFaceDown,  false);
        io.AddKeyEvent(ImGuiKey_GamepadFaceRight, false);
        io.AddKeyEvent(ImGuiKey_GamepadL1,        false);
        io.AddKeyEvent(ImGuiKey_GamepadR1,        false);
        io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickLeft,  false, 0.0f);
        io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickRight, false, 0.0f);
        io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickUp,    false, 0.0f);
        io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickDown,  false, 0.0f);
    }

    void FeedInput()
    {
        State& st = State::Get();
        ImGuiIO& io = ImGui::GetIO();
        const bool capt = st.Captures();
        float ovCursorX = 0.0f, ovCursorY = 0.0f;
        const bool ovCursorValid = !capt && ml::input::CursorOverlayPosition(&ovCursorX, &ovCursorY);
        const ml::game::WorldMapSnapshot map = ovCursorValid ? ml::game::ReadWorldMapSnapshot() : ml::game::WorldMapSnapshot{};
        st.mapFilterCaptureMouse = map.known && map.open && ovCursorValid &&
            ovCursorX >= g_mapTypePanelRect.x && ovCursorX <= g_mapTypePanelRect.z &&
            ovCursorY >= g_mapTypePanelRect.y && ovCursorY <= g_mapTypePanelRect.w;
        const ml::game::StorageSnapshot stor = ovCursorValid ? ml::game::ReadStorageSnapshot() : ml::game::StorageSnapshot{};
        static bool s_storageMouseLatch = false;
        const bool storageRectValid = (g_storagePanelRect.z > g_storagePanelRect.x && g_storagePanelRect.w > g_storagePanelRect.y);
        const bool storageLmbDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        const float storagePad = 5.0f;
        const bool insideStorage = stor.personalOpen && ovCursorValid && storageRectValid &&
            ovCursorX >= (g_storagePanelRect.x - storagePad) && ovCursorX <= (g_storagePanelRect.z + storagePad) &&
            ovCursorY >= (g_storagePanelRect.y - storagePad) && ovCursorY <= (g_storagePanelRect.w + storagePad);
        if (!stor.personalOpen || !ovCursorValid || !storageLmbDown)
            s_storageMouseLatch = false;
        else if (insideStorage)
            s_storageMouseLatch = true;
        st.storageOverlayCaptureMouse = stor.personalOpen && ovCursorValid && (insideStorage || s_storageMouseLatch);
        io.MouseDrawCursor = capt;
        static bool s_wasCapt = false;
        if (capt != s_wasCapt) { s_wasCapt = capt; if (capt) input::MenuOpened(); else input::MenuClosed(); }
        if (capt) input::FeedMouse(io);
        else if (st.mapFilterCaptureMouse || st.storageOverlayCaptureMouse)
        {
            io.AddMousePosEvent(ovCursorX, ovCursorY);
            io.AddMouseButtonEvent(ImGuiMouseButton_Left, (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0);
            const float wh = input::ConsumePendingWheel();
            if (wh != 0.0f) io.AddMouseWheelEvent(0.0f, wh);
            io.AddFocusEvent(true);
        }
        else
        {
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
            io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
            io.AddFocusEvent(capt);
        } // nothing hovers or reacts while watching

        static bool s_gamepadFed = false;
        static WORD s_prevPadButtons = 0;
        XINPUT_STATE pad{};
        if (capt && ml::hooks::ReadActivePad(&pad))
        {
            io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
            const WORD btn = pad.Gamepad.wButtons;
            io.AddKeyEvent(ImGuiKey_GamepadDpadLeft,  (btn & XINPUT_GAMEPAD_DPAD_LEFT)  != 0);
            io.AddKeyEvent(ImGuiKey_GamepadDpadRight, (btn & XINPUT_GAMEPAD_DPAD_RIGHT) != 0);
            io.AddKeyEvent(ImGuiKey_GamepadDpadUp,    (btn & XINPUT_GAMEPAD_DPAD_UP)    != 0);
            io.AddKeyEvent(ImGuiKey_GamepadDpadDown,  (btn & XINPUT_GAMEPAD_DPAD_DOWN)  != 0);
            io.AddKeyEvent(ImGuiKey_GamepadFaceDown,  (btn & XINPUT_GAMEPAD_A) != 0);
            io.AddKeyEvent(ImGuiKey_GamepadFaceRight, (btn & XINPUT_GAMEPAD_B) != 0);
            io.AddKeyEvent(ImGuiKey_GamepadL1,        (btn & XINPUT_GAMEPAD_LEFT_SHOULDER)  != 0);
            io.AddKeyEvent(ImGuiKey_GamepadR1,        (btn & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0);

            if ((btn & XINPUT_GAMEPAD_LEFT_SHOULDER) && !(s_prevPadButtons & XINPUT_GAMEPAD_LEFT_SHOULDER))
                s_gamepadTabDelta = -1;
            if ((btn & XINPUT_GAMEPAD_RIGHT_SHOULDER) && !(s_prevPadButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER))
                s_gamepadTabDelta = +1;
            s_prevPadButtons = btn;

            const float lxL = MapAnalogAxis(static_cast<SHORT>(-std::max<int>(pad.Gamepad.sThumbLX, -32767)), XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE, 32767);
            const float lxR = MapAnalogAxis(pad.Gamepad.sThumbLX, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE, 32767);
            const float lyU = MapAnalogAxis(pad.Gamepad.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE, 32767);
            const float lyD = MapAnalogAxis(static_cast<SHORT>(-std::max<int>(pad.Gamepad.sThumbLY, -32767)), XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE, 32767);
            io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickLeft,  lxL > 0.0f, lxL);
            io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickRight, lxR > 0.0f, lxR);
            io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickUp,    lyU > 0.0f, lyU);
            io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickDown,  lyD > 0.0f, lyD);
            s_gamepadFed = true;
        }
        else if (s_gamepadFed)
        {
            ReleaseGamepadKeys(io);
            s_prevPadButtons = 0;
            s_gamepadFed = false;
        }
    }

    void Render()
    {
        State& st = State::Get();
        const bool dataReady = st.dataReady.load(std::memory_order_acquire);
        static bool s_syncedBootAppearance = false;
        if (dataReady)
        {
            if (!s_syncedBootAppearance)
            {
                s_syncedBootAppearance = true;
                const RadarOptions bootOpt = MapPins::GetOptions();
                ApplyUserAppearance(bootOpt.menuScale, bootOpt.menuPalette, true, bootOpt.fontScale, bootOpt.cardScale);
            }
            PollPersonalMilestones(MapPins::GetOptions());
        }

        // When menu is closed, never block the DX12 Render Thread waiting on Settings::Mutex()
        // and never run disk SaveIfDirty I/O inside Present() (handled by Worker Thread).
        static std::string s_appliedLang;
        static bool        s_langInit = false;
        static bool        s_cachedShowHud = true;
        static bool        s_cachedAutoLoot = true;
        static float       s_menuAlpha = 0.0f;

        ImGuiIO& io = ImGui::GetIO();
        const float fadeStep = (io.DeltaTime > 0.0f ? io.DeltaTime : (1.0f / 60.0f)) / 0.14f;
        s_menuAlpha = st.menuOpen
            ? std::min(1.0f, s_menuAlpha + fadeStep)
            : std::max(0.0f, s_menuAlpha - fadeStep);

        if (!st.menuOpen && s_menuAlpha <= 0.005f)
        {
            if (g_repositionCompass)
            {
                if (g_repositionChanged) CommitCompassReposition(g_repositionPosX, g_repositionPosY);
                g_repositionCompass = false;
                g_repositionExitReq = false;
                g_repositionDragging = false;
                g_repositionChanged = false;
                g_repositionSnappedX = false;
            }
            std::unique_lock<std::recursive_mutex> tryLk(Settings::Mutex(), std::try_to_lock);
            if (tryLk.owns_lock())
            {
                const Config& rc = Settings::Get();
                s_cachedShowHud = rc.showHud;
                s_cachedAutoLoot = rc.enabled;
                if (!s_langInit) { s_appliedLang = rc.language; s_langInit = true; }
                else if (rc.language != s_appliedLang) { s_appliedLang = rc.language; Text::Load(rc.language.c_str()); g_fontsDirty = true; }
            }
            if (s_cachedShowHud || st.noticeImportant) DrawNotice();
            DrawRadarHud(s_cachedAutoLoot, s_appliedLang);
            if (dataReady)
            {
                const RadarOptions hudOpt = MapPins::GetOptions();
                DrawNearbyPopIn(hudOpt, s_lastToastBR);
                DrawLootTicker(true);
                DrawGameMapOverlay();
                DrawStorageOverlay();
            }
            st.textCapture = false;
            if (st.rebindCapture) { st.rebindCapture = false; g_rebindTarget = -1; }
            return;
        }

        // Menu is open (or fading out): if closing, avoid stalling Render Thread on mutex
        std::unique_lock<std::recursive_mutex> menuLk(Settings::Mutex(), std::defer_lock);
        if (st.menuOpen)
            menuLk.lock();
        else if (!menuLk.try_lock())
        {
            if (s_cachedShowHud || st.noticeImportant) DrawNotice();
            DrawRadarHud(s_cachedAutoLoot, s_appliedLang);
            if (dataReady)
            {
                const RadarOptions hudOpt = MapPins::GetOptions();
                DrawNearbyPopIn(hudOpt, s_lastToastBR);
                DrawLootTicker(true);
                DrawGameMapOverlay();
                DrawStorageOverlay();
            }
            return;
        }

        Config& c = Settings::Get();
        s_cachedShowHud = c.showHud;
        s_cachedAutoLoot = c.enabled;
        if (!s_langInit) { s_appliedLang = c.language; s_langInit = true; }
        else if (c.language != s_appliedLang) { s_appliedLang = c.language; Text::Load(c.language.c_str()); g_fontsDirty = true; }

        const bool capt = st.menuOpen && st.Captures();

        if (c.showHud || st.noticeImportant) DrawNotice();
        DrawRadarHud(c.enabled, s_appliedLang);

        if (g_repositionCompass && st.menuOpen)
        {
            st.menuWatch = false;
            DrawCompassRepositionMode();
            st.textCapture = false;
            if (st.rebindCapture) { st.rebindCapture = false; g_rebindTarget = -1; }
            return;
        }

        {
            const ImVec2 disp = io.DisplaySize;
            const float minW = std::min(1920.0f * 0.60f, std::max(520.0f, disp.x - 32.0f));
            const float minH = std::min(1080.0f * 0.60f, std::max(440.0f, disp.y - 32.0f));
            const float winW = std::min(std::max(960.0f * g_scale, disp.x * 0.90f), std::max(520.0f, disp.x - 32.0f));
            const float winH = std::min(std::max(940.0f * g_scale, disp.y * 0.90f), std::max(440.0f, disp.y - 32.0f));
            ImGui::SetNextWindowSizeConstraints(ImVec2(minW, minH), ImVec2(FLT_MAX, FLT_MAX));
            const ImGuiCond sizePosCond = g_resizeMenu ? ImGuiCond_Always : ImGuiCond_Once;
            ImGui::SetNextWindowSize(ImVec2(winW, winH), sizePosCond);
            ImGui::SetNextWindowPos(ImVec2(std::max(8.0f, (disp.x - winW) * 0.5f), std::max(8.0f, (disp.y - winH) * 0.5f)), sizePosCond);
            g_resizeMenu = false;
        }
        bool open = st.menuOpen;
        const bool closingFade = !st.menuOpen;
        const ImGuiWindowFlags watchFlags = (st.menuWatch || closingFade)
            ? (ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus)
            : 0;
        if (st.menuWatch) ImGui::SetNextWindowBgAlpha(0.76f * s_menuAlpha);
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, s_menuAlpha);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        if (ImGui::Begin("CrimsonQoL", &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | watchFlags))
        {
            const ImVec2 winMin = ImGui::GetWindowPos();
            const ImVec2 winSize = ImGui::GetWindowSize();
            const ImVec2 winMax(winMin.x + winSize.x, winMin.y + winSize.y);

            bool   drawHeaderFg = false;
            float  fgHeaderClipMaxX = winMax.x;
            ImVec2 fgEmbPos(0, 0), fgEmbSize(0, 0);
            ImVec2 fgPctPos(0, 0);
            ImFont* fgHeadFont = nullptr;
            float  fgPctFontSz = 0.0f;
            char   fgPctBuf[24] = {};

            if (!dataReady)
            {
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(kGold, "CrimsonQoL");
                ImGui::Separator();
                ImGui::Dummy(ImVec2(0, 16.0f * g_scale));
                ImGui::TextDisabled("%s", TR("Loading databases..."));
                ImGui::PopTextWrapPos();
            }
            else
            {
            ImGui::PushTextWrapPos(0.0f);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            static ChecklistStats s_hdrCachedStats{};
            static uint64_t s_hdrCachedStatsVer = 0;
            const uint64_t hdrChkVer = Checklist::Version();
            if (s_hdrCachedStatsVer != hdrChkVer)
            {
                s_hdrCachedStats = Checklist::ComputeStats();
                s_hdrCachedStatsVer = hdrChkVer;
            }
            const ChecklistStats& cs = s_hdrCachedStats;
            const float pct = cs.total > 0 ? static_cast<float>(cs.owned) / static_cast<float>(cs.total) : 0.0f;
            RadarOptions opt = MapPins::GetOptions();
            bool optDirty = false;

            // --- CRIMSONQOL TOP HEADER BAR ---
            {
                const float headerH = 54.0f * g_scale;
                const ImVec2 headerMin = winMin;
                const ImVec2 headerMax(winMax.x, winMin.y + headerH);
                const float sideMargin = 36.0f * g_scale;

                snprintf(fgPctBuf, sizeof fgPctBuf, "%.0f %%", pct * 100.0f);
                char cntBuf[48];
                snprintf(cntBuf, sizeof cntBuf, TR("%d of %d"), cs.owned, cs.total);

                ImFont* hFont = g_fontHead ? g_fontHead : ImGui::GetFont();
                const float hFontSz = hFont->FontSize;
                const ImVec2 titSz = hFont->CalcTextSizeA(hFontSz, FLT_MAX, 0.0f, TR("Collection"));
                const float pctFontSz = std::min(hFontSz, 20.0f * g_scale);
                const ImVec2 pctSz = hFont->CalcTextSizeA(pctFontSz, FLT_MAX, 0.0f, fgPctBuf);
                const ImVec2 cntSz = ImGui::CalcTextSize(cntBuf);

                const float titleX = winMin.x + sideMargin;
                const float embW = 144.0f * g_scale;
                const float embH = 72.0f * g_scale;
                const float embX = titleX + titSz.x + 8.0f * g_scale;
                const float embY = headerMin.y + (headerH - embH) * 0.5f;
                const float cntX = embX + embW + 8.0f * g_scale;
                const float cntEndX = cntX + cntSz.x;
                const float headY = headerMin.y + (headerH - titSz.y) * 0.5f;
                const float cntY = headerMin.y + (headerH - cntSz.y) * 0.5f + 1.0f * g_scale;

                // Right top controls anchored with 56.0f * g_scale right margin so X clears the baroque corner
                const float rightMargin = 56.0f * g_scale;
                float gapX = 8.0f * g_scale;
                const float btnH = 32.0f * g_scale;
                const float barBtnY = headerMin.y + (headerH - btnH) * 0.5f;

                const AppMode topMode = Settings::DetectMode(c);
                const char* modeBtnText =
                    (topMode == AppMode::TrackerOnly)    ? TR("Mode · Tracker") :
                    (topMode == AppMode::TrackerAndLoot) ? TR("Mode · Loot") :
                    (topMode == AppMode::Full)           ? TR("Mode · Full") :
                                                           TR("Mode · Custom");
                const bool modeHasOrb = (topMode == AppMode::TrackerAndLoot || topMode == AppMode::Full);

                const bool trkPaused = loot::IsTrackingPaused();
                const std::string activeProfRaw  = Paths::ActiveProfile();
                const std::string activeProfDisp = ProfileDisplayName(activeProfRaw);
                char profBtnBuf[160];
                if (trkPaused)
                {
                    const std::string pausedName = activeProfDisp + " \xC2\xB7 " + TR("PAUSED");
                    snprintf(profBtnBuf, sizeof profBtnBuf, TR("Profile: %s"), pausedName.c_str());
                }
                else
                {
                    snprintf(profBtnBuf, sizeof profBtnBuf, TR("Profile: %s"), activeProfDisp.c_str());
                }

                float profW = std::clamp(ImGui::CalcTextSize(profBtnBuf).x + 34.0f * g_scale,
                                         116.0f * g_scale, 224.0f * g_scale);
                float revW  = std::max(114.0f * g_scale, ImGui::CalcTextSize(TR("Spoilers")).x + 36.0f * g_scale);
                float modeW = std::max(modeHasOrb ? 184.0f * g_scale : 168.0f * g_scale,
                                       ImGui::CalcTextSize(modeBtnText).x +
                                       (modeHasOrb ? (btnH * 1.12f + 14.0f * g_scale) : (36.0f * g_scale)));
                float obsW  = std::max(102.0f * g_scale, ImGui::CalcTextSize(TR("Watch")).x + 36.0f * g_scale);
                const float tipW = btnH;
                const float clsW = btnH;

                // Protect header width for long locales and narrow viewports so buttons and centered wordmark never overlap
                const float totalHeaderAvail = std::max(tipW + clsW + 240.0f * g_scale,
                                                        (winMax.x - rightMargin) - (cntEndX + 12.0f * g_scale));
                float fixedRightW = revW + modeW + obsW + tipW + clsW + 4.0f * gapX;
                if (profW + 24.0f * g_scale + fixedRightW > totalHeaderAvail)
                {
                    gapX  = 5.0f * g_scale;
                    profW = std::clamp(ImGui::CalcTextSize(profBtnBuf).x + 22.0f * g_scale,
                                       92.0f * g_scale, 168.0f * g_scale);
                    revW  = std::max(84.0f * g_scale, ImGui::CalcTextSize(TR("Spoilers")).x + 20.0f * g_scale);
                    modeW = std::max(122.0f * g_scale,
                                     ImGui::CalcTextSize(modeBtnText).x +
                                     (modeHasOrb ? (btnH * 1.12f + 10.0f * g_scale) : (22.0f * g_scale)));
                    obsW  = std::max(78.0f * g_scale, ImGui::CalcTextSize(TR("Watch")).x + 20.0f * g_scale);
                    const float flexAvail = std::max(280.0f * g_scale,
                                                     totalHeaderAvail - (tipW + clsW + 4.0f * gapX + 16.0f * g_scale));
                    const float flexSum = profW + revW + modeW + obsW;
                    if (flexSum > flexAvail && flexSum > 1.0f)
                    {
                        const float k = flexAvail / flexSum;
                        profW = std::max(78.0f * g_scale, profW * k);
                        revW  = std::max(64.0f * g_scale, revW * k);
                        modeW = std::max(96.0f * g_scale, modeW * k);
                        obsW  = std::max(60.0f * g_scale, obsW * k);
                    }
                    fixedRightW = revW + modeW + obsW + tipW + clsW + 4.0f * gapX;
                }
                const float fixedStartX = std::max(titleX + 80.0f * g_scale, winMax.x - rightMargin - fixedRightW);
                const float profBtnX    = cntEndX + 12.0f * g_scale;
                const float profEndX    = std::min(fixedStartX - 8.0f * g_scale, profBtnX + profW);
                const float headerLeftClipMaxX = std::max(titleX + 40.0f * g_scale, std::min(cntEndX + 6.0f * g_scale, fixedStartX - 10.0f * g_scale));

                const float gapLeftX  = std::max(cntEndX, profEndX + 4.0f * g_scale);
                const float gapRightX = fixedStartX;

                // Clipped header background: alternating mirrored stone tile + double gold divider + centered glyphs
                dl->PushClipRect(headerMin, headerMax, true);
                ml::ui::Widgets::DrawHeaderStoneAndGlyphs(dl, headerMin, headerMax, gapLeftX, gapRightX, g_scale, hFont);

                dl->PushClipRect(headerMin, ImVec2(headerLeftClipMaxX, headerMax.y), true);
                dl->AddText(hFont, hFontSz, ImVec2(titleX + 1.0f * g_scale, headY + 1.0f * g_scale),
                            IM_COL32(6, 7, 10, 200), TR("Collection"));
                dl->AddText(hFont, hFontSz, ImVec2(titleX, headY), IM_COL32(223, 194, 130, 255), TR("Collection")); // #DFC282
                dl->AddText(ImVec2(cntX + 1.0f * g_scale, cntY + 1.0f * g_scale),
                            IM_COL32(6, 7, 10, 190), cntBuf);
                dl->AddText(ImVec2(cntX, cntY), IM_COL32(184, 178, 166, 255), cntBuf);
                dl->PopClipRect();
                dl->PopClipRect();

                // Top-left Profile Selector placed cleanly between "%d of %d" and centered CrimsonQoL title
                if (profEndX > profBtnX + 48.0f * g_scale)
                {
                    ImGui::SetCursorScreenPos(ImVec2(profBtnX, barBtnY));
                    const float actualProfW = profEndX - profBtnX;
                    if (ml::ui::Widgets::DrawTopRectButton("##top_profile", profBtnBuf, ImVec2(actualProfW, btnH), g_scale, false, false, !Paths::IsDefaultProfileName(activeProfRaw.c_str())))
                    {
                        ImGui::SetNextWindowPos(ImVec2(profBtnX, barBtnY + btnH + 4.0f * g_scale), ImGuiCond_Appearing);
                        ImGui::OpenPopup("##ml_profile_popup");
                    }
                    if (trkPaused)
                    {
                        const ImVec2 pp0 = ImGui::GetItemRectMin();
                        const ImVec2 pp1 = ImGui::GetItemRectMax();
                        dl->AddRect(pp0, pp1, IM_COL32(212, 154, 74, 230), 2.0f * g_scale, 0, 1.5f * g_scale);
                        dl->AddCircleFilled(ImVec2(pp0.x + 8.0f * g_scale, (pp0.y + pp1.y) * 0.5f),
                                            3.2f * g_scale, IM_COL32(228, 168, 78, 255), 12);
                    }
                    if (ImGui::IsItemHovered())
                    {
                        if (trkPaused)
                        {
                            ImGui::SetTooltip("%s\n%s", profBtnBuf,
                                              loot::WasAutoPausedBySaveChange()
                                                  ? TR("Tracking auto-paused on save change. Confirm or switch profile, then click Resume tracking.")
                                                  : TR("Tracking is paused. Collection marks, auto-pins and opened chests will not record until resumed."));
                        }
                        else
                        {
                            ImGui::SetTooltip("%s\n%s", profBtnBuf, TR("Playthrough Profiles"));
                        }
                    }
                }

                // Top-right action buttons matching reference sprites
                ImGui::SetCursorScreenPos(ImVec2(fixedStartX, barBtnY));
                if (ml::ui::Widgets::DrawTopRectButton("##top_spoilers", TR("Spoilers"), ImVec2(revW, btnH), g_scale, false))
                {
                    opt.noSpoilers = !opt.noSpoilers;
                    optDirty = true;
                }
                if (ImGui::IsItemHovered() && opt.noSpoilers)
                    ImGui::SetTooltip("%s", TR("Spoilers hidden"));

                ImGui::SameLine(0.0f, gapX);
                ImVec2 modeBtnMin(fixedStartX, barBtnY);
                ImVec2 modeBtnMax(fixedStartX + modeW, barBtnY + btnH);
                {
                    if (ml::ui::Widgets::DrawTopRectButton("##top_mode", modeBtnText, ImVec2(modeW, btnH), g_scale,
                                                           modeHasOrb, false, topMode == AppMode::Full))
                    {
                        ImGui::OpenPopup("##ml_mode_popup");
                    }
                    modeBtnMin = ImGui::GetItemRectMin();
                    modeBtnMax = ImGui::GetItemRectMax();
                    if (topMode == AppMode::Full)
                    {
                        dl->AddRect(modeBtnMin, modeBtnMax, IM_COL32(223, 194, 130, 215), 2.0f * g_scale, 0, 1.3f * g_scale);
                    }
                    else if (topMode == AppMode::Custom)
                    {
                        dl->AddRect(modeBtnMin, modeBtnMax, IM_COL32(212, 154, 74, 210), 2.0f * g_scale, 0, 1.3f * g_scale);
                    }
                    if (s_openTopModePopupNext)
                    {
                        s_openTopModePopupNext = false;
                        ImGui::OpenPopup("##ml_mode_popup");
                    }
                    if (ImGui::IsItemHovered() && !ImGui::IsPopupOpen("##ml_mode_popup"))
                        ImGui::SetTooltip("%s\n%s", modeBtnText, TR("Operating Mode"));
                }

                ImGui::SameLine(0.0f, gapX);
                if (ml::ui::Widgets::DrawTopRectButton("##top_watch", TR("Watch"), ImVec2(obsW, btnH), g_scale, false))
                    st.menuWatch = true;

                ImGui::SameLine(0.0f, gapX);
                if (ml::ui::Widgets::DrawTopSquareButton("##ml_tips", "?", ImVec2(tipW, btnH), g_scale, false))
                    ImGui::OpenPopup("##ml_shortcut_tips_popup");
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", TR("Shortcut Tips"));

                ImGui::SameLine(0.0f, gapX);
                if (ml::ui::Widgets::DrawTopSquareButton("##ml_close", "X", ImVec2(clsW, btnH), g_scale, true))
                    open = false;

                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * g_scale, 12.0f * g_scale));
                const ImGuiViewport* modeVp = ImGui::GetMainViewport();
                const float vpMinX = modeVp ? modeVp->WorkPos.x : 0.0f;
                const float vpMaxX = modeVp ? (modeVp->WorkPos.x + modeVp->WorkSize.x) : 1920.0f;
                const float modePopTargetW = std::min(460.0f * g_scale, std::max(360.0f * g_scale, (vpMaxX - vpMinX) - 24.0f * g_scale));
                if (ImGui::IsPopupOpen("##ml_mode_popup"))
                {
                    const float modePopX = std::max(vpMinX + 8.0f * g_scale,
                                                    std::min(modeBtnMin.x, vpMaxX - modePopTargetW - 8.0f * g_scale));
                    ImGui::SetNextWindowPos(ImVec2(modePopX, modeBtnMax.y + 4.0f * g_scale), ImGuiCond_Always);
                    ImGui::SetNextWindowSizeConstraints(ImVec2(modePopTargetW, 0.0f), ImVec2(modePopTargetW + 40.0f * g_scale, FLT_MAX));
                }
                if (ImGui::BeginPopup("##ml_mode_popup"))
                {
                    if (g_fontSub) ImGui::PushFont(g_fontSub);
                    ImGui::TextColored(kGold, "%s", TR("Operating Mode"));
                    if (g_fontSub) ImGui::PopFont();
                    ml::ui::Widgets::GradientDivider(g_scale, 4.0f);

                    const AppMode popMode = Settings::DetectMode(c);
                    if (popMode == AppMode::Custom)
                    {
                        ImGui::TextColored(ml::ui::Tokens::kAmberWarn, "%s", TR("Current mode: Custom"));
                        ImGui::Dummy(ImVec2(0.0f, 3.0f * g_scale));
                    }

                    const float popW = std::max(modePopTargetW - 28.0f * g_scale, ImGui::GetContentRegionAvail().x);
                    const char* d0 = TR("Collection, World Map, Radar and Pins only. Auto-loot, F10/F11 hotkeys and slot expansion off.");
                    const char* d1 = TR("Enables automatic looting and gathering (F10/F11) while keeping vanilla bag and storage slot limits.");
                    const char* d2 = TR("Full automatic looting plus safe native 1460-slot capacity for backpack and storage chests.");
                    const float h0 = CalcModeChoiceCardHeight(d0, popW);
                    const float h1 = CalcModeChoiceCardHeight(d1, popW);
                    const float h2 = CalcModeChoiceCardHeight(d2, popW);
                    bool m0 = false, m1 = false, m2 = false;
                    DrawModeChoiceCard("##pop_mode_0", TR("Tracker-Only"), d0,
                                       popMode == AppMode::TrackerOnly, IM_COL32(196, 178, 142, 235), popW, h0, m0);
                    ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
                    DrawModeChoiceCard("##pop_mode_1", TR("Tracker + Auto-Loot"), d1,
                                       popMode == AppMode::TrackerAndLoot, ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kSageText), popW, h1, m1);
                    ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
                    DrawModeChoiceCard("##pop_mode_2", TR("Full (Loot + 1460 Slots)"), d2,
                                       popMode == AppMode::Full, ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kGoldChamp), popW, h2, m2);

                    if (m0) ApplyOperatingModeUI(c, AppMode::TrackerOnly);
                    if (m1) ApplyOperatingModeUI(c, AppMode::TrackerAndLoot);
                    if (m2) ApplyOperatingModeUI(c, AppMode::Full);

                    if (c.bagMaxSlots > 0 || c.storageMaxSlots > 0 || s_showCapDowngradeNotice)
                    {
                        ImGui::Dummy(ImVec2(0.0f, 5.0f * g_scale));
                        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + popW);
                        ImGui::TextColored(ml::ui::Tokens::kAmberWarn, "%s",
                                           TR("Vanilla capacity applies fully on next save reload; clear excess items first."));
                        ImGui::PopTextWrapPos();
                    }

                    ml::ui::Widgets::GradientDivider(g_scale, 5.0f);
                    if (PrettyButton(TR("Open Settings..."), false, nullptr, 12.0f, 5.0f, 3.0f))
                    {
                        s_ccNav = CcNavMode::SettingsView;
                        s_ccCfgTab = 0;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }

                ImGui::SetNextWindowSizeConstraints(ImVec2(320.0f * g_scale, 0.0f), ImVec2(410.0f * g_scale, FLT_MAX));
                if (ImGui::BeginPopup("##ml_profile_popup"))
                {
                    if (g_fontSub) ImGui::PushFont(g_fontSub);
                    ImGui::TextColored(kGold, "%s", TR("Playthrough Profiles"));
                    if (g_fontSub) ImGui::PopFont();
                    ml::ui::Widgets::GradientDivider(g_scale, 4.0f);

                    const float popW = std::max(290.0f * g_scale, ImGui::GetContentRegionAvail().x);
                    const std::vector<std::string> profiles = Paths::ListProfiles();
                    const std::string curProf = Paths::ActiveProfile();

                    if (loot::IsTrackingPaused())
                    {
                        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + popW);
                        ImGui::TextColored(ml::ui::Tokens::kAmberWarn, "%s",
                                           loot::WasAutoPausedBySaveChange()
                                               ? TR("Tracking auto-paused on save change. Confirm or switch profile, then click Resume tracking.")
                                               : TR("Tracking is paused. Collection marks, auto-pins and opened chests will not record until resumed."));
                        ImGui::PopTextWrapPos();
                        ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
                    }

                    for (size_t pi = 0; pi < profiles.size(); ++pi)
                    {
                        const std::string& pName = profiles[pi];
                        const bool isCur = (_stricmp(pName.c_str(), curProf.c_str()) == 0);
                        const std::string disp = ProfileDisplayName(pName);
                        char rowId[64];
                        snprintf(rowId, sizeof rowId, "##pop_prof_row_%zu", pi);
                        const float rowH = 28.0f * g_scale;
                        const bool clicked = ImGui::InvisibleButton(rowId, ImVec2(popW, rowH));
                        const bool hov = ImGui::IsItemHovered();
                        const ImVec2 rp0 = ImGui::GetItemRectMin();
                        const ImVec2 rp1 = ImGui::GetItemRectMax();
                        ImDrawList* pdl = ImGui::GetWindowDrawList();
                        if (isCur || hov)
                        {
                            pdl->AddRectFilled(rp0, rp1,
                                               isCur ? IM_COL32(34, 29, 21, 230) : IM_COL32(24, 27, 34, 210),
                                               3.0f * g_scale);
                            pdl->AddRect(rp0, rp1,
                                         isCur ? IM_COL32(216, 185, 121, 185) : IM_COL32(196, 173, 132, 95),
                                         3.0f * g_scale, 0, 1.0f * g_scale);
                        }
                        const ImU32 txtCol = isCur
                            ? ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kGoldChamp)
                            : ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kIvoryText);
                        pdl->AddText(ImVec2(rp0.x + 10.0f * g_scale, rp0.y + (rowH - ImGui::GetFontSize()) * 0.5f),
                                     txtCol, disp.c_str());
                        if (isCur)
                        {
                            const char* badge = TR("ACTIVE");
                            ImFont* smF = g_fontSmall ? g_fontSmall : ImGui::GetFont();
                            const ImVec2 bsz = smF->CalcTextSizeA(smF->FontSize, FLT_MAX, 0.0f, badge);
                            pdl->AddText(smF, smF->FontSize,
                                         ImVec2(rp1.x - bsz.x - 10.0f * g_scale, rp0.y + (rowH - bsz.y) * 0.5f),
                                         ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kGoldChamp), badge);
                        }
                        if (clicked)
                            SwitchProfile(c, pName.c_str());
                    }

                    ml::ui::Widgets::GradientDivider(g_scale, 5.0f);
                    static bool s_showInlineCreate = false;
                    static char s_popupNewProf[48] = "";
                    if (!s_showInlineCreate)
                    {
                        if (PrettyButton(TR("+ New profile"), false, nullptr, 10.0f, 4.5f, 3.0f))
                        {
                            s_showInlineCreate = true;
                            s_popupNewProf[0] = '\0';
                        }
                    }
                    else
                    {
                        ImGui::SetNextItemWidth(popW - 82.0f * g_scale);
                        const bool enter = ImGui::InputTextWithHint("##new_prof_popup_in", TR("Profile name..."),
                                                                    s_popupNewProf, sizeof s_popupNewProf,
                                                                    ImGuiInputTextFlags_EnterReturnsTrue);
                        ImGui::SameLine(0.0f, 6.0f * g_scale);
                        if (PrettyButton(TR("Create"), true, nullptr, 10.0f, 4.5f, 3.0f) || enter)
                        {
                            const std::string clean = Paths::CleanProfileName(s_popupNewProf);
                            if (clean.empty() || clean == "Default")
                                SetProfileFeedback(TR("Enter a valid profile name (no slashes, '..' or reserved characters)."), true);
                            else if (Paths::ProfileExists(clean.c_str()))
                                SetProfileFeedback(TR("A profile with that name already exists."), true);
                            else if (Paths::CreateProfile(clean.c_str()))
                            {
                                const bool wasSingle = (profiles.size() <= 1);
                                s_popupNewProf[0] = '\0';
                                s_showInlineCreate = false;
                                SwitchProfile(c, clean.c_str());
                                if (wasSingle && !c.pauseOnSaveChange)
                                    s_suggestPauseOnSaveChange = true;
                            }
                            else
                                SetProfileFeedback(TR("Could not create profile."), true);
                        }
                    }

                    if (s_profFeedback[0] && static_cast<LONG>(s_profFeedbackUntil - GetTickCount()) > 0)
                    {
                        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + popW);
                        ImGui::TextColored(s_profFeedbackErr ? ml::ui::Tokens::kDangerText : ml::ui::Tokens::kGoldChamp,
                                           "%s", s_profFeedback);
                        ImGui::PopTextWrapPos();
                    }

                    if ((s_suggestPauseOnSaveChange || profiles.size() >= 2) && !c.pauseOnSaveChange)
                    {
                        ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
                        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + popW);
                        ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s",
                                           TR("Multi-save tip: enable 'Auto-pause tracking on save change' to avoid mixing progress across playthroughs."));
                        ImGui::PopTextWrapPos();
                        if (PrettyButton(TR("Enable auto-pause on save change"), false, nullptr, 10.0f, 4.0f, 3.0f))
                        {
                            c.pauseOnSaveChange = true;
                            s_suggestPauseOnSaveChange = false;
                            Settings::MarkDirty();
                            Settings::Save();
                        }
                    }

                    ml::ui::Widgets::GradientDivider(g_scale, 5.0f);
                    const bool nowPaused = loot::IsTrackingPaused();
                    if (PrettyButton(nowPaused ? TR("Resume tracking") : TR("Pause tracking"),
                                     nowPaused, nullptr, 10.0f, 4.5f, 3.0f))
                    {
                        SetUserTrackingPaused(c, !nowPaused);
                    }
                    ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
                    if (PrettyButton(TR("Manage profiles in Settings..."), false, nullptr, 10.0f, 4.5f, 3.0f))
                    {
                        s_ccNav = CcNavMode::SettingsView;
                        s_ccCfgTab = 0;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }

                if (ImGui::BeginPopup("##ml_shortcut_tips_popup"))
                {
                    if (g_fontSub) ImGui::PushFont(g_fontSub);
                    ImGui::TextColored(kGold, "%s", TR("Keyboard & Mouse Shortcuts"));
                    if (g_fontSub) ImGui::PopFont();
                    ImGui::SameLine(0.0f, 10.0f * g_scale);
                    if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                    ImGui::TextColored(ml::ui::Tokens::kMutedText, "v%s", ML_VERSION_FULL);
                    if (g_fontSmall) ImGui::PopFont();
                    ml::ui::Widgets::GradientDivider(g_scale, 4.0f);
                    const std::string menuKeyStr = Settings::KeyName(c.menuKey);
                    ml::ui::Widgets::Keycap(menuKeyStr.c_str(), TR("Close"), g_scale);
                    ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
                    ml::ui::Widgets::Keycap("CTRL+F", TR("Search"), g_scale);
                    ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
                    ml::ui::Widgets::Keycap("ESC", TR("Clear Filters"), g_scale);
                    ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
                    ml::ui::Widgets::Keycap(TR("RMB"), TR("Quick Actions"), g_scale);
                    ImGui::Dummy(ImVec2(0.0f, 4.0f * g_scale));
                    ml::ui::Widgets::Keycap("SHIFT+LMB", TR("Compare equipment"), g_scale);
                    ImGui::EndPopup();
                }
                ImGui::PopStyleVar();

                if (optDirty) MapPins::SetOptions(opt);

                drawHeaderFg = true;
                fgHeaderClipMaxX = headerLeftClipMaxX;
                fgEmbPos  = ImVec2(embX, embY);
                fgEmbSize = ImVec2(embW, embH);
                fgPctPos  = ImVec2(embX + (embW - pctSz.x) * 0.5f,
                                   embY + (embH - pctSz.y) * 0.5f);
                fgHeadFont = hFont;
                fgPctFontSz = pctFontSz;

                // Reset cursor cleanly below header bar + divider + diamond emblem tip
                ImGui::SetCursorScreenPos(ImVec2(winMin.x + ImGui::GetStyle().WindowPadding.x, headerMax.y + 12.0f * g_scale));
                ImGui::Dummy(ImVec2(0.0f, 0.0f));
            }

            if (st.menuWatch)
            {
                const std::string menuKeyName = Settings::KeyName(c.menuKey);
                if (c.keyWatch) ImGui::TextColored(kGold, TR("Watch mode: the game has your controls. %s to interact, %s to close."), menuKeyName.c_str(), Settings::KeyName(c.keyWatch));
                else            ImGui::TextColored(kGold, TR("Watch mode: the game has your controls. %s to interact."), menuKeyName.c_str());
            }

            if (ImGui::BeginChild("##cc_main_area", ImVec2(0, 0), ImGuiChildFlags_None))
            {
                DrawCollectionBody(c);
            }
            ImGui::EndChild();
            ImGui::PopTextWrapPos();
            }

            // Final layer order on the window's own DrawList with fullscreen clip rect
            // (unclipped across top border & divider, while staying behind popups/tooltips):
            // 1. Outer perimeter double gold border + 4 mirrored baroque corner filigrees (84x84)
            // 2. Diamond emblem (144x72) + "9 %" in #F2EDE2 centered in the dark core
            ImDrawList* fdl = ImGui::GetWindowDrawList();
            fdl->PushClipRectFullScreen();
            const float winAlpha = std::clamp(ImGui::GetStyle().Alpha, 0.0f, 1.0f);
            const int   a255 = static_cast<int>(255.0f * winAlpha + 0.5f);
            ml::ui::Widgets::DrawWindowOuterFrame(fdl, winMin, winMax, g_scale);
            if (drawHeaderFg && winAlpha > 0.005f &&
                fgEmbPos.x + fgEmbSize.x <= fgHeaderClipMaxX + 12.0f * g_scale)
            {
                if (const ImTextureID embTex = ml::hooks::GetTopDiamondEmblemTex())
                {
                    fdl->AddImage(embTex, fgEmbPos,
                                  ImVec2(fgEmbPos.x + fgEmbSize.x, fgEmbPos.y + fgEmbSize.y),
                                  ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                                  IM_COL32(255, 255, 255, a255));
                }
                else
                {
                    const float ecx = fgEmbPos.x + fgEmbSize.x * 0.5f;
                    const float ecy = fgEmbPos.y + fgEmbSize.y * 0.5f;
                    fdl->AddQuadFilled(ImVec2(ecx, fgEmbPos.y + 4.0f * g_scale),
                                       ImVec2(fgEmbPos.x + fgEmbSize.x * 0.76f, ecy),
                                       ImVec2(ecx, fgEmbPos.y + fgEmbSize.y - 4.0f * g_scale),
                                       ImVec2(fgEmbPos.x + fgEmbSize.x * 0.24f, ecy),
                                       IM_COL32(18, 20, 27, a255));
                }
                if (fgHeadFont)
                {
                    fdl->AddText(fgHeadFont, fgPctFontSz,
                                 ImVec2(fgPctPos.x + 1.0f * g_scale, fgPctPos.y + 1.0f * g_scale),
                                 IM_COL32(6, 7, 10, static_cast<int>(210.0f * winAlpha + 0.5f)), fgPctBuf);
                    fdl->AddText(fgHeadFont, fgPctFontSz, fgPctPos,
                                 IM_COL32(242, 237, 226, a255), fgPctBuf);
                }
            }
            fdl->PopClipRect();
        }
        ImGui::End();
        ImGui::PopStyleVar(3);
        if (dataReady)
        {
            const RadarOptions hudOpt = MapPins::GetOptions();
            DrawNearbyPopIn(hudOpt, s_lastToastBR);
            DrawLootTicker(true);
        }
        if (st.menuOpen && !open) { st.menuOpen = false; st.menuWatch = false; }
        st.textCapture = capt && io.WantTextInput;
    }
}
