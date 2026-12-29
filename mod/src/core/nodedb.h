#pragma once
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace ml
{
    // What a gather node is, looked up by the prefab it was placed from. The
    // id a node reports is not stable between sessions, so the prefab path is
    // the only durable name it has; every path is a row of the game's gimmick
    // table, and that row's tags say what kind of gathering it is.
    struct NodeType
    {
        std::string prefab;   // basename, lower case, without _scenecollector
        std::string kind;     // plant, ore, stone, wood, item
        std::string itemKey;  // what it yields, when the name gives it; may be empty
        std::string name;     // for the log and the Nearby list
        // True when the kind is the game's own gimmick tag, false when the
        // generator guessed it from the prefab name. A guess decides which
        // switch the node answers to; only the game's word buys the long
        // arming reach, since a guess once claimed shop counters and pipework.
        bool tagged = false;
        // True when `tagged` came only from the loose-item folder rule rather
        // than an explicit game tag or runtime sighting.
        bool fromFolder = false;
        // A pick-up rather than something the player collects. Both answer to
        // the Ground items switch, and only one of them fills when it is armed.
        bool pickup = false;
        // The game drives this gimmick through states and triggers, and the
        // table can say nothing about what it holds. A piece of loot's row
        // carries a name, an id, a catch tag and the logout effect; the Marni
        // EMP capsule carries GimmickOnEnterState, and the Demeniss knowledge
        // tower carries UnnamedTrigger_0. Written for pick-up rows only, and
        // only where nothing else could judge the thing, so a mechanism that
        // pays out real loot is still loot. A table without the column leaves
        // this false, which is how every build before this one behaved.
        bool driven = false;
        // Whether the game will break this node when the mod drives the swing
        // and the break at it. The row says so itself: a vein carries
        // SelfForceBreakImpulse or a BreakProjectileKey, and the ore chunks a
        // vein drops carry neither, because they are picked up. Driving a
        // break at one of those does nothing at all, which is what made
        // bismuth look intermittent. A table without the column leaves this
        // true, so the old behaviour and the learning fallback still apply.
        bool breaks = true;
        // Picked by driving the game's own state event at the gimmick, the
        // way water is drawn from a well bucket, because the collect
        // interaction arming uses never reaches it. Palmar Leaves and kudzu
        // vines are the two the game builds this way. A table without the
        // column leaves this false, which is how every build before this one
        // behaved: it armed them forever and picked nothing.
        bool statePick = false;
        // Everything the gimmick row says this node can hand over, as item
        // string keys. The itemKey above is one item the generator could name
        // from the prefab, and 835 of the 966 rows have none; this is read out
        // of the row's own drop entries instead and covers 302 of them.
        //
        // It is a set of possibilities, not a promise of one item, so the only
        // safe use is refusing a node when the rules refuse every entry. A
        // spurious entry then makes the mod more willing to touch the node, and
        // a missing one is what the learned [NodeYields] net covers.
        std::vector<std::string> yields;
    };

    namespace NodeDb
    {
        bool Load();   // MasterLooter.nodes.tsv next to the plugin, else the copy compiled in
        bool Loaded();
        const char* Source();
        int  Count();
        // Rows marked statepick; 2 on game 2.03.00. Zero means the column was
        // not read.
        int  StatePickCount();
        // `path` is the full prefab path as the game holds it. The folder is
        // dropped and a _scenecollector wrapper normalised away before lookup.
        const NodeType* ByPrefab(const char* path);
        // The key ByPrefab looks up: basename, lower case, no extension or wrapper.
        std::string PrefabKey(const char* path);
        // Display-only label formatting for a node without an item DB row:
        // - Non-containers keep "<name> node".
        // - Containers omit " node" and replace noisy internal engine names with "Chest"/"Container".
        inline const char* FormatDisplayName(const NodeType& nt, char* buf, size_t cap)
        {
            if (!buf || cap == 0) return "";
            if (nt.kind == "container")
            {
                std::string lo;
                lo.reserve(nt.name.size());
                for (unsigned char ch : nt.name)
                    lo.push_back(static_cast<char>(std::tolower(ch)));

                const bool noisy =
                    lo.empty() ||
                    lo.rfind("in ", 0) == 0 ||
                    lo.rfind("ex ", 0) == 0 ||
                    lo.rfind("cd ", 0) == 0 ||
                    lo.find("in dff") != std::string::npos ||
                    lo.find("ex dff") != std::string::npos ||
                    lo.find("gimmick") != std::string::npos ||
                    lo.find("index0") != std::string::npos ||
                    lo.find("kwe") != std::string::npos ||
                    lo.find("hellhound") != std::string::npos;

                if (noisy)
                {
                    const bool isChest = (lo.find("chest") != std::string::npos);
                    std::snprintf(buf, cap, "%s", isChest ? "Chest" : "Container");
                }
                else
                {
                    std::snprintf(buf, cap, "%s", nt.name.c_str());
                }
                return buf;
            }
            std::snprintf(buf, cap, "%s node", nt.name.c_str());
            return buf;
        }

        // Display-only sanitizer for raw internal prefab paths/identifiers
        // (e.g. "/object/cd_gimmick/00_common/interior/dff/gimmick_box_chest_02.prefab" -> "Chest 02").
        // Leaves normal localized/display names untouched.
        inline const char* CleanPrefabDisplayName(const char* raw, char* buf, size_t cap)
        {
            if (!buf || cap == 0) return "";
            if (!raw || !raw[0]) { buf[0] = 0; return buf; }

            auto startsWithCI = [](const char* s, const char* pfx) -> bool {
                for (; *pfx; ++s, ++pfx)
                    if (!*s || std::tolower(static_cast<unsigned char>(*s)) != std::tolower(static_cast<unsigned char>(*pfx)))
                        return false;
                return true;
            };

            const bool looksRaw =
                std::strchr(raw, '/') != nullptr ||
                std::strchr(raw, '\\') != nullptr ||
                startsWithCI(raw, "gimmick_");
            if (!looksRaw)
            {
                std::snprintf(buf, cap, "%s", raw);
                return buf;
            }

            const char* base = raw;
            for (const char* p = raw; *p; ++p)
                if (*p == '/' || *p == '\\') base = p + 1;

            std::string s(base);
            if (s.size() > 7)
            {
                std::string tail = s.substr(s.size() - 7);
                for (char& ch : tail) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                if (tail == ".prefab") s.resize(s.size() - 7);
            }
            if (startsWithCI(s.c_str(), "gimmick_") || startsWithCI(s.c_str(), "gimmick-"))
                s.erase(0, 8);

            // Collapse box_chest variants cleanly to "Chest" or "Chest <num>".
            if (startsWithCI(s.c_str(), "box_chest") || startsWithCI(s.c_str(), "box-chest"))
            {
                size_t pos = 9;
                while (pos < s.size() && (s[pos] == '_' || s[pos] == '-')) ++pos;
                size_t numEnd = pos;
                while (numEnd < s.size() && std::isdigit(static_cast<unsigned char>(s[numEnd]))) ++numEnd;
                if (numEnd > pos && (numEnd == s.size() || s[numEnd] == '_' || s[numEnd] == '-'))
                    std::snprintf(buf, cap, "Chest %.*s", static_cast<int>(numEnd - pos), s.c_str() + pos);
                else
                    std::snprintf(buf, cap, "Chest");
                return buf;
            }

            std::string out;
            out.reserve(s.size());
            bool newWord = true;
            for (unsigned char ch : s)
            {
                if (ch == '_' || ch == '-' || ch == ' ')
                {
                    if (!out.empty() && out.back() != ' ') out.push_back(' ');
                    newWord = true;
                }
                else
                {
                    out.push_back(static_cast<char>(newWord ? std::toupper(ch) : std::tolower(ch)));
                    newWord = false;
                }
            }
            while (!out.empty() && out.back() == ' ') out.pop_back();
            std::snprintf(buf, cap, "%s", out.empty() ? "Object" : out.c_str());
            return buf;
        }
    }
}
