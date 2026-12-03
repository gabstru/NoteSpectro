#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <vector>

struct ChordIdentification
{
    int noteCount = 0;
    juce::String primaryName;
    juce::String alternatives;
    juce::String notesSummary;

    bool hasSelection() const noexcept { return noteCount > 0; }
};

class ChordIdentifier
{
public:
    static juce::String pitchClassName(int pitchClass)
    {
        static constexpr std::array<const char*, 12> kJazzNames {{
                                                                         "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
                                                                 }};
        const int pc = ((pitchClass % 12) + 12) % 12;
        return juce::String(kJazzNames[static_cast<size_t>(pc)]);
    }

    static juce::String midiNoteName(int midiNote)
    {
        const int pc = ((midiNote % 12) + 12) % 12;
        const int octave = (midiNote / 12) - 1;
        return pitchClassName(pc) + juce::String(octave);
    }

    static ChordIdentification identify(const std::set<int>& midiNotes)
    {
        ChordIdentification out;
        out.noteCount = static_cast<int>(midiNotes.size());
        if (midiNotes.empty())
            return out;

        juce::StringArray noteNames;
        uint16_t pcMask = 0u;
        const int bassPc = ((*midiNotes.begin() % 12) + 12) % 12;

        for (int midi : midiNotes)
        {
            noteNames.add(midiNoteName(midi));
            const int pc = ((midi % 12) + 12) % 12;
            pcMask = static_cast<uint16_t>(pcMask | static_cast<uint16_t>(1u << pc));
        }

        out.notesSummary = noteNames.joinIntoString(" - ");

        const int numPcs = popcount12(pcMask);
        if (numPcs == 1)
        {
            out.primaryName = pitchClassName(bassPc);
            return out;
        }

        if (numPcs == 2)
        {
            int otherPc = bassPc;
            for (int p = 0; p < 12; ++p)
            {
                if (((pcMask & static_cast<uint16_t>(1u << p)) != 0u) && p != bassPc)
                {
                    otherPc = p;
                    break;
                }
            }

            const int iv = (otherPc - bassPc + 12) % 12;
            if (iv == 7)
            {
                out.primaryName = pitchClassName(bassPc) + "5";
                return out;
            }

            static constexpr std::array<const char*, 12> kIntervalNames {{
                                                                                 "Unison", "m2", "M2", "m3", "M3", "P4",
                                                                                 "Tritone", "P5", "m6", "M6", "m7", "M7"
                                                                         }};
            out.primaryName = pitchClassName(bassPc) + " + " + pitchClassName(otherPc)
                              + " (" + juce::String(kIntervalNames[static_cast<size_t>(iv)]) + ")";
            return out;
        }

        std::vector<Candidate> candidates;
        candidates.reserve(32);

        collectMatches(pcMask, bassPc, true, 0.0f, candidates);

        const uint16_t upperMask = static_cast<uint16_t>(pcMask & ~static_cast<uint16_t>(1u << bassPc));
        if (popcount12(upperMask) >= 3)
            collectMatches(upperMask, bassPc, false, 0.6f, candidates);

        if (candidates.empty())
        {
            out.primaryName = "Non-standard chord";
            return out;
        }

        std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b)
        {
            if (a.score < b.score)
                return true;
            if (b.score < a.score)
                return false;
            return a.name < b.name;
        });

        std::vector<Candidate> unique;
        unique.reserve(candidates.size());
        for (const auto& c : candidates)
        {
            const bool alreadyIn = std::any_of(unique.begin(), unique.end(), [&](const Candidate& u)
            {
                return u.name == c.name;
            });
            if (!alreadyIn)
                unique.push_back(c);
        }

        out.primaryName = unique.front().name;

        juce::StringArray altNames;
        const float bestScore = unique.front().score;
        for (size_t i = 1; i < unique.size() && altNames.size() < 2; ++i)
        {
            if (unique[i].score <= bestScore + 1.85f)
                altNames.add(unique[i].name);
        }

        if (!altNames.isEmpty())
            out.alternatives = altNames.joinIntoString("  /  ");

        return out;
    }

private:
    struct Template
    {
        const char* suffix;
        uint16_t required;
        uint16_t optional;
        float penalty;
    };

    struct Candidate
    {
        float score = 0.0f;
        juce::String name;
    };

    static constexpr uint16_t bit(int iv) noexcept
    {
        return static_cast<uint16_t>(1u << (iv % 12));
    }

    template <typename... Ints>
    static constexpr uint16_t mask(Ints... ivs) noexcept
    {
        return static_cast<uint16_t>((bit(ivs) | ...));
    }

    static int popcount12(uint16_t m) noexcept
    {
        int count = 0;
        for (int i = 0; i < 12; ++i)
        {
            if ((m & static_cast<uint16_t>(1u << i)) != 0u)
                ++count;
        }
        return count;
    }

    static void collectMatches(uint16_t pcMask,
                               int bassPc,
                               bool bassIsPartOfChord,
                               float extraPenalty,
                               std::vector<Candidate>& outCandidates)
    {
        static constexpr std::array<Template, 69> kTemplates {{
                                                                      { "",          mask(0, 4, 7),             0u,             0.0f },
                                                                      { "m",         mask(0, 3, 7),             0u,             0.0f },
                                                                      { "dim",       mask(0, 3, 6),             0u,             1.0f },
                                                                      { "aug",       mask(0, 4, 8),             0u,             1.4f },
                                                                      { "sus2",      mask(0, 2, 7),             0u,             1.0f },
                                                                      { "sus4",      mask(0, 5, 7),             0u,             1.0f },
                                                                      { "5",         mask(0, 7),                0u,             0.5f },
                                                                      { "(b5)",      mask(0, 4, 6),             0u,             2.9f },

                                                                      { "6",         mask(0, 4, 9),             mask(7),        1.2f },
                                                                      { "m6",        mask(0, 3, 9),             mask(7),        1.2f },
                                                                      { "add9",      mask(0, 4, 2),             mask(7),        1.5f },
                                                                      { "m(add9)",   mask(0, 3, 2),             mask(7),        1.5f },
                                                                      { "add11",     mask(0, 4, 5),             mask(7),        2.1f },
                                                                      { "m(add11)",  mask(0, 3, 5),             mask(7),        2.1f },
                                                                      { "add#11",    mask(0, 4, 6),             mask(7),        2.9f },
                                                                      { "6/9",       mask(0, 4, 9, 2),          mask(7),        1.8f },
                                                                      { "m6/9",      mask(0, 3, 9, 2),          mask(7),        1.8f },
                                                                      { "6sus4",     mask(0, 5, 7, 9),          0u,             2.3f },

                                                                      { "maj7",      mask(0, 4, 11),            mask(7),        0.8f },
                                                                      { "7",         mask(0, 4, 10),            mask(7),        0.8f },
                                                                      { "m7",        mask(0, 3, 10),            mask(7),        0.8f },
                                                                      { "m(maj7)",   mask(0, 3, 11),            mask(7),        1.7f },
                                                                      { "m7b5",      mask(0, 3, 6, 10),         0u,             1.2f },
                                                                      { "dim7",      mask(0, 3, 6, 9),          0u,             1.2f },
                                                                      { "aug7",      mask(0, 4, 8, 10),         0u,             2.0f },
                                                                      { "maj7#5",    mask(0, 4, 8, 11),         0u,             2.0f },
                                                                      { "7b5",       mask(0, 4, 6, 10),         0u,             2.2f },
                                                                      { "maj7b5",    mask(0, 4, 6, 11),         0u,             2.4f },

                                                                      { "7sus4",     mask(0, 5, 10),            mask(7),        1.2f },
                                                                      { "7sus2",     mask(0, 2, 10),            mask(7),        1.2f },
                                                                      { "maj7sus4",  mask(0, 5, 11),            mask(7),        1.9f },
                                                                      { "maj7sus2",  mask(0, 2, 11),            mask(7),        1.9f },
                                                                      { "9sus4",     mask(0, 5, 10, 2),         mask(7),        1.6f },
                                                                      { "13sus4",    mask(0, 5, 10, 9),         mask(7, 2),     2.0f },
                                                                      { "7b9sus4",   mask(0, 5, 10, 1),         mask(7),        2.3f },

                                                                      { "maj9",      mask(0, 4, 11, 2),         mask(7),        1.3f },
                                                                      { "9",         mask(0, 4, 10, 2),         mask(7),        1.3f },
                                                                      { "m9",        mask(0, 3, 10, 2),         mask(7),        1.3f },
                                                                      { "m9(maj7)",  mask(0, 3, 11, 2),         mask(7),        2.2f },
                                                                      { "m9b5",      mask(0, 3, 6, 10, 2),      0u,             2.2f },
                                                                      { "9#5",       mask(0, 4, 8, 10, 2),      0u,             2.4f },
                                                                      { "maj9#5",    mask(0, 4, 8, 11, 2),      0u,             2.5f },

                                                                      { "m11",       mask(0, 3, 10, 5),         mask(7, 2),     1.8f },
                                                                      { "11",        mask(0, 4, 10, 5),         mask(7, 2),     2.3f },
                                                                      { "maj7#11",   mask(0, 4, 11, 6),         mask(7),        1.9f },
                                                                      { "maj9#11",   mask(0, 4, 11, 2, 6),      mask(7),        2.0f },
                                                                      { "7#11",      mask(0, 4, 10, 6),         mask(7),        2.0f },
                                                                      { "9#11",      mask(0, 4, 10, 2, 6),      mask(7),        2.1f },
                                                                      { "m11b5",     mask(0, 3, 6, 10, 5),      mask(2),        2.4f },

                                                                      { "maj13",     mask(0, 4, 11, 9),         mask(7, 2),     1.9f },
                                                                      { "maj13#11",  mask(0, 4, 11, 6, 9),      mask(7, 2),     2.3f },
                                                                      { "13",        mask(0, 4, 10, 9),         mask(7, 2),     1.7f },
                                                                      { "13#11",     mask(0, 4, 10, 6, 9),      mask(7, 2),     2.2f },
                                                                      { "m13",       mask(0, 3, 10, 9),         mask(7, 2, 5),  1.9f },

                                                                      { "7b9",       mask(0, 4, 10, 1),         mask(7),        1.8f },
                                                                      { "7#9",       mask(0, 4, 10, 3),         mask(7),        1.8f },
                                                                      { "7b13",      mask(0, 4, 10, 8),         mask(7),        2.0f },
                                                                      { "9b13",      mask(0, 4, 10, 2, 8),      mask(7),        2.3f },
                                                                      { "7b9b13",    mask(0, 4, 10, 1, 8),      mask(7),        2.2f },
                                                                      { "7#9b13",    mask(0, 4, 10, 3, 8),      mask(7),        2.2f },
                                                                      { "7b9#9",     mask(0, 4, 10, 1, 3),      mask(7),        2.4f },
                                                                      { "7b9#11",    mask(0, 4, 10, 1, 6),      mask(7),        2.3f },
                                                                      { "7#9#11",    mask(0, 4, 10, 3, 6),      mask(7),        2.3f },
                                                                      { "7alt",      mask(0, 4, 10, 1, 3, 8),   mask(6),        2.5f },
                                                                      { "13b9",      mask(0, 4, 10, 1, 9),      mask(7),        2.2f },
                                                                      { "13#9",      mask(0, 4, 10, 3, 9),      mask(7),        2.2f },
                                                                      { "13b9#11",   mask(0, 4, 10, 1, 6, 9),   mask(7),        2.6f },
                                                                      { "m7b9",      mask(0, 3, 10, 1),         mask(7),        2.5f },
                                                                      { "dim(maj7)", mask(0, 3, 6, 11),         0u,             2.4f }
                                                              }};

        for (int root = 0; root < 12; ++root)
        {
            if ((pcMask & static_cast<uint16_t>(1u << root)) == 0u)
                continue;

            const uint16_t rel = static_cast<uint16_t>(
                    ((pcMask >> root) | (pcMask << (12 - root))) & 0x0FFFu);
            const bool isRootBass = (root == bassPc) && bassIsPartOfChord;

            for (const auto& tpl : kTemplates)
            {
                if ((rel & tpl.required) != tpl.required)
                    continue;

                const uint16_t allowed = static_cast<uint16_t>(tpl.required | tpl.optional);
                if ((rel & static_cast<uint16_t>(~allowed)) != 0u)
                    continue;

                float score = tpl.penalty + extraPenalty;
                if (!isRootBass)
                    score += 2.2f;

                if (((tpl.optional & bit(7)) != 0u) && ((rel & bit(7)) == 0u))
                {
                    const bool hasSeventh = ((tpl.required & (bit(10) | bit(11))) != 0u);
                    score += hasSeventh ? 0.8f : 1.8f;
                }

                juce::String name = pitchClassName(root) + juce::String(tpl.suffix);
                if (!isRootBass)
                    name += "/" + pitchClassName(bassPc);

                outCandidates.push_back(Candidate { score, std::move(name) });
            }
        }
    }
};