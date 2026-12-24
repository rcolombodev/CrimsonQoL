#pragma once
// Auto-generated static charKey alias tables for OwnedMercenaryManager roster sync.
// Mounts: exact EN+PT character.paloc name matches restricted to mercInfoRow in {1, 2, 5}
//         (excludes 8 flagged boss/battle-boar/bandit entries).
// Pets:   exact EN+PT character.paloc name matches restricted to mercInfoRow == 9
//         plus 6 Forest Rabbit coat variants (1004055..1004060 -> 30001).
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace ml::roster
{
    struct CharKeyAlias
    {
        uint32_t aliasKey;
        uint32_t canonicalKey;
    };

    inline constexpr CharKeyAlias kMountAliases[165] = {
        { 2000u, 1003120u }, { 2002u, 1001172u }, { 2021u, 1003120u }, { 2022u, 1003120u },
        { 2023u, 1003120u }, { 2024u, 1003120u }, { 2025u, 1003120u }, { 2026u, 2001u },
        { 2027u, 2001u }, { 2028u, 2001u }, { 2029u, 2001u }, { 2030u, 2001u },
        { 2031u, 1001172u }, { 2032u, 1001172u }, { 2033u, 1001172u }, { 2034u, 1001172u },
        { 2035u, 1001172u }, { 2036u, 2005u }, { 2037u, 2005u }, { 2038u, 2005u },
        { 2039u, 2005u }, { 2040u, 2005u }, { 2052u, 2011u }, { 2053u, 2011u },
        { 2054u, 2011u }, { 2055u, 2011u }, { 2056u, 2011u }, { 2057u, 1001172u },
        { 2058u, 1001172u }, { 29448u, 1003915u }, { 30116u, 30048u }, { 30191u, 30048u },
        { 31357u, 1003120u }, { 31364u, 2001u }, { 31370u, 1001172u }, { 31373u, 2005u },
        { 31470u, 1003120u }, { 31476u, 2001u }, { 31482u, 1001172u }, { 31485u, 2005u },
        { 31487u, 1003120u }, { 31493u, 2001u }, { 31499u, 1001172u }, { 31502u, 2005u },
        { 32337u, 2011u }, { 32340u, 2011u }, { 32348u, 2011u }, { 32501u, 1003120u },
        { 32502u, 1003120u }, { 32503u, 1003120u }, { 32504u, 1003120u }, { 32505u, 1003120u },
        { 32506u, 1003120u }, { 32507u, 1003120u }, { 32508u, 1003120u }, { 32509u, 1003120u },
        { 32510u, 1003120u }, { 32511u, 1003120u }, { 32512u, 1003120u }, { 32513u, 1003120u },
        { 32514u, 1003120u }, { 32515u, 1003120u }, { 32516u, 2001u }, { 32517u, 2001u },
        { 32518u, 2001u }, { 32519u, 2001u }, { 32520u, 2001u }, { 32521u, 2001u },
        { 32522u, 2001u }, { 32523u, 2001u }, { 32524u, 2001u }, { 32525u, 2001u },
        { 32526u, 2001u }, { 32527u, 2001u }, { 32528u, 2001u }, { 32529u, 2001u },
        { 32530u, 2001u }, { 32531u, 1001172u }, { 32532u, 1001172u }, { 32533u, 1001172u },
        { 32534u, 1001172u }, { 32535u, 1001172u }, { 32537u, 1001172u }, { 32538u, 1001172u },
        { 32539u, 1001172u }, { 32540u, 1001172u }, { 32541u, 1001172u }, { 32542u, 1001172u },
        { 32543u, 1001172u }, { 32544u, 1001172u }, { 32545u, 1001172u }, { 32546u, 2005u },
        { 32548u, 2005u }, { 32549u, 2005u }, { 32550u, 2005u }, { 32552u, 2005u },
        { 32553u, 2005u }, { 32554u, 2005u }, { 32556u, 2005u }, { 32557u, 2005u },
        { 32558u, 2005u }, { 32559u, 2005u }, { 32560u, 2005u }, { 32591u, 2011u },
        { 32592u, 2011u }, { 32593u, 2011u }, { 32594u, 2011u }, { 32595u, 2011u },
        { 32596u, 2011u }, { 32597u, 2011u }, { 32601u, 2011u }, { 32602u, 2011u },
        { 32603u, 2011u }, { 32604u, 2011u }, { 32605u, 2011u }, { 32606u, 1001172u },
        { 32607u, 1001172u }, { 32701u, 2001u }, { 32702u, 2001u }, { 32704u, 2001u },
        { 32705u, 2001u }, { 32962u, 1003120u }, { 38007u, 2001u }, { 1000343u, 1003120u },
        { 1000390u, 2005u }, { 1000491u, 1003912u }, { 1001054u, 2001u }, { 1001173u, 1001172u },
        { 1001463u, 1001172u }, { 1001465u, 2005u }, { 1001466u, 2001u }, { 1001471u, 2005u },
        { 1001477u, 2001u }, { 1003538u, 1003120u }, { 1003539u, 1003120u }, { 1003540u, 1003120u },
        { 1003541u, 1003120u }, { 1003542u, 2001u }, { 1003543u, 2001u }, { 1003565u, 1003120u },
        { 1003776u, 1001077u }, { 1003792u, 30374u }, { 1003911u, 1000270u }, { 1003913u, 1000264u },
        { 1003995u, 1001009u }, { 1003996u, 1001009u }, { 1003997u, 1001009u }, { 1003998u, 1001009u },
        { 1003999u, 1001009u }, { 1004000u, 1001009u }, { 1004001u, 1001009u }, { 1004002u, 1001009u },
        { 1004003u, 1001009u }, { 1004004u, 1001009u }, { 1004005u, 1001009u }, { 1004006u, 1001009u },
        { 1004007u, 1001009u }, { 1004008u, 1001009u }, { 1004009u, 1001009u }, { 1004010u, 1003769u },
        { 1004011u, 1000264u }, { 1004012u, 1000264u }, { 1004013u, 1000264u }, { 1004014u, 1000264u },
        { 1004015u, 1000264u },
    };

    inline constexpr CharKeyAlias kPetAliases[112] = {
        { 30007u, 1000296u }, { 30022u, 1003682u }, { 30024u, 1000312u }, { 30189u, 30001u },
        { 31467u, 1000359u }, { 31504u, 30045u }, { 31505u, 30045u }, { 31506u, 30045u },
        { 31507u, 30045u }, { 31510u, 30045u }, { 31511u, 1000349u }, { 1000313u, 1000312u },
        { 1000314u, 1000312u }, { 1000315u, 1000312u }, { 1000316u, 1000312u }, { 1000317u, 1000318u },
        { 1000319u, 1000318u }, { 1000320u, 1000318u }, { 1000321u, 1000318u }, { 1000322u, 1000318u },
        { 1000323u, 1000328u }, { 1000324u, 1000328u }, { 1000325u, 1000328u }, { 1000326u, 1000328u },
        { 1000327u, 1000328u }, { 1000337u, 1000318u }, { 1000346u, 1000349u }, { 1000347u, 1000349u },
        { 1000348u, 1000349u }, { 1000350u, 1000349u }, { 1000356u, 1000359u }, { 1000357u, 1000359u },
        { 1000358u, 1000359u }, { 1000364u, 31468u }, { 1000365u, 31468u }, { 1000366u, 31468u },
        { 1000367u, 31468u }, { 1002258u, 1003666u }, { 1003665u, 1003666u }, { 1003667u, 30186u },
        { 1003668u, 30186u }, { 1003669u, 30186u }, { 1003670u, 30186u }, { 1003671u, 30186u },
        { 1003672u, 30186u }, { 1003673u, 30186u }, { 1003674u, 1001396u }, { 1003675u, 1001396u },
        { 1003676u, 1001396u }, { 1003677u, 1001396u }, { 1003678u, 1001396u }, { 1003679u, 1001396u },
        { 1003680u, 1001396u }, { 1003681u, 1003682u }, { 1003683u, 1003682u }, { 1003684u, 1003682u },
        { 1003685u, 1003682u }, { 1003686u, 1003682u }, { 1003687u, 1003682u }, { 1003688u, 31336u },
        { 1003689u, 31336u }, { 1003690u, 31336u }, { 1003691u, 31336u }, { 1003692u, 31336u },
        { 1003693u, 31336u }, { 1003694u, 31336u }, { 1003695u, 31400u }, { 1003696u, 31400u },
        { 1003697u, 31400u }, { 1003698u, 31400u }, { 1003699u, 31400u }, { 1003700u, 32181u },
        { 1003701u, 32181u }, { 1003702u, 32181u }, { 1003703u, 32181u }, { 1003704u, 32181u },
        { 1003705u, 32181u }, { 1003706u, 32181u }, { 1003707u, 32181u }, { 1003708u, 32181u },
        { 1003709u, 32181u }, { 1003710u, 32189u }, { 1003711u, 32189u }, { 1003712u, 32189u },
        { 1003713u, 32189u }, { 1003926u, 32881u }, { 1003927u, 32882u }, { 1003928u, 32883u },
        { 1003929u, 32884u }, { 1003930u, 32885u }, { 1003931u, 32886u }, { 1003932u, 30084u },
        { 1003933u, 30081u }, { 1003951u, 1000312u }, { 1003952u, 1000296u }, { 1003959u, 1000318u },
        { 1003960u, 1000328u }, { 1003961u, 1000349u }, { 1004055u, 30001u }, { 1004056u, 30001u },
        { 1004057u, 30001u }, { 1004058u, 30001u }, { 1004059u, 30001u }, { 1004060u, 30001u },
        { 1004061u, 30046u }, { 1004062u, 30046u }, { 1004063u, 30046u }, { 1004064u, 30046u },
        { 1004065u, 30046u }, { 1004066u, 30038u }, { 1004067u, 31410u }, { 1004068u, 31410u },
    };

    inline uint32_t LookupAlias(const CharKeyAlias* table, size_t count, uint32_t aliasKey)
    {
        const auto* begin = table;
        const auto* end   = table + count;
        const auto* it    = std::lower_bound(begin, end, aliasKey,
            [](const CharKeyAlias& e, uint32_t key) { return e.aliasKey < key; });
        return (it != end && it->aliasKey == aliasKey) ? it->canonicalKey : 0u;
    }

    inline bool IsMountAliasMercRow(uint16_t mercInfoRow)
    {
        return mercInfoRow == 1u || mercInfoRow == 2u || mercInfoRow == 5u;
    }

    inline bool IsPetMercRow(uint16_t mercInfoRow)
    {
        return mercInfoRow == 9u;
    }

    inline uint32_t ResolveMountAlias(uint32_t charKey, uint16_t mercInfoRow)
    {
        if (!IsMountAliasMercRow(mercInfoRow)) return 0u;
        return LookupAlias(kMountAliases, sizeof(kMountAliases) / sizeof(kMountAliases[0]), charKey);
    }

    inline uint32_t ResolvePetAlias(uint32_t charKey, uint16_t mercInfoRow)
    {
        if (!IsPetMercRow(mercInfoRow)) return 0u;
        return LookupAlias(kPetAliases, sizeof(kPetAliases) / sizeof(kPetAliases[0]), charKey);
    }

    // Pure roster-entry -> canonical synthKey resolver (shared by engine and unit tests).
    // Policy:
    // - Mounts: direct hit allowed regardless of mercInfoRow (covers DLC + sea turtles);
    //           aliases restricted strictly to mercInfoRow in {1, 2, 5}.
    // - Pets:   BOTH direct hits and aliases restricted strictly to mercInfoRow == 9.
    template <typename MountCheckFn, typename PetCheckFn>
    inline uint32_t ResolveRosterSynthKey(uint32_t charKey, uint16_t mercInfoRow,
                                          MountCheckFn&& hasMountSynth,
                                          PetCheckFn&& hasPetSynth,
                                          bool* outIsMount = nullptr)
    {
        if (!charKey) return 0u;
        const uint32_t directMount = 0x81000000u | charKey;
        if (hasMountSynth(directMount))
        {
            if (outIsMount) *outIsMount = true;
            return directMount;
        }
        if (const uint32_t canonMount = ResolveMountAlias(charKey, mercInfoRow))
        {
            const uint32_t s = 0x81000000u | canonMount;
            if (hasMountSynth(s))
            {
                if (outIsMount) *outIsMount = true;
                return s;
            }
        }
        if (IsPetMercRow(mercInfoRow))
        {
            const uint32_t directPet = 0x82000000u | charKey;
            if (hasPetSynth(directPet))
            {
                if (outIsMount) *outIsMount = false;
                return directPet;
            }
            if (const uint32_t canonPet = ResolvePetAlias(charKey, mercInfoRow))
            {
                const uint32_t s = 0x82000000u | canonPet;
                if (hasPetSynth(s))
                {
                    if (outIsMount) *outIsMount = false;
                    return s;
                }
            }
        }
        return 0u;
    }
} // namespace ml::roster
