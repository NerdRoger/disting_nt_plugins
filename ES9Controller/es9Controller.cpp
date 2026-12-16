#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstring>
#include <new>
#include <string_view>

#include <distingnt/api.h>
#include <distingnt/serialisation.h>
#include <distingnt/slot.h>

namespace {

constexpr int kArm = 0;
constexpr int kMidiThru = kArm + 1;
constexpr int kMixSmoothing = kMidiThru + 1;
constexpr int kDcBlocking1 = kMixSmoothing + 1;
constexpr int kDcBlockingPairs = 7;
constexpr int kFirstLink = kDcBlocking1 + kDcBlockingPairs;
constexpr int kNumLinks = 31;
constexpr int kFirstOutputLink = 23;
constexpr int kNumMixers = 2;
constexpr int kMixerChannels = 8;
constexpr int kMixerPairs = kMixerChannels / 2;
constexpr int kTotalOutputs = kNumMixers * kMixerChannels;
constexpr int kUsbChannels = 2 * kMixerChannels;
constexpr int kUsbInput1 = kFirstLink + kNumLinks;
constexpr int kUsbOutput1 = kUsbInput1 + kUsbChannels;
constexpr int kUsbRoutingParams = 2 * kUsbChannels;
constexpr int kFirstMixerParameter = kUsbInput1 + kUsbRoutingParams;
constexpr int kRoutingParamsPerMixer = 2 * kMixerChannels;
constexpr int kMixParamsPerMixer = kMixerChannels * kMixerChannels;
constexpr int kParamsPerMixer = kRoutingParamsPerMixer + kMixParamsPerMixer;
constexpr int kNumParameters = kFirstMixerParameter + kNumMixers * kParamsPerMixer;
constexpr int kFirstMixer2Link = kFirstOutputLink + kMixerPairs;
constexpr uint32_t kAllLinkBits = (1u << kNumLinks) - 1;

constexpr int kStereoMonoFields = 2 * kMixerChannels;
constexpr int kStereoMixSize = kStereoMonoFields + kMixerPairs;
// Value identities in the preset, independent of the editable slot numbers.
constexpr int kStereoValues = kMixerChannels * kMixerChannels;
constexpr int kMonoPairedValues = kStereoValues + kMixerPairs * kStereoMixSize;
constexpr int kSavedValuesPerMixer = kMonoPairedValues + kMixerChannels * kMixerPairs;
constexpr int kNumSavedValues = kNumMixers * kSavedValuesPerMixer;
constexpr int kPresetVersion = 1;
constexpr uint16_t kUnbound = 0xfffe;
constexpr uint16_t kUnused = 0xffff;
constexpr int kMacroMuteDb = -73;
constexpr int kMaxDb = 12;
static_assert(kNumParameters == 233 && kNumParameters <= 256 && kNumSavedValues <= kUnbound);

constexpr int mixerInputStart(int mixer)
{
    return kFirstMixerParameter + mixer * kParamsPerMixer;
}

constexpr int mixerOutputStart(int mixer)
{
    return mixerInputStart(mixer) + kMixerChannels;
}

constexpr int mixFirstParameter(int output)
{
    return mixerInputStart(output / kMixerChannels) + kRoutingParamsPerMixer +
        (output % kMixerChannels) * kMixerChannels;
}

constexpr int mixSlot(int parameter)
{
    if (parameter < kFirstMixerParameter || parameter >= kNumParameters)
        return -1;
    const int offset = parameter - kFirstMixerParameter;
    const int field = offset % kParamsPerMixer - kRoutingParamsPerMixer;
    return field < 0 ? -1 : (offset / kParamsPerMixer) * kMixParamsPerMixer + field;
}

constexpr int mixParameter(int slot)
{
    return mixFirstParameter(slot / kMixerChannels) + slot % kMixerChannels;
}

constexpr int monoValue(int output, int input)
{
    return (output / kMixerChannels) * kSavedValuesPerMixer + (output % kMixerChannels) * kMixerChannels + input;
}

constexpr int stereoValue(int output, int field)
{
    return (output / kMixerChannels) * kSavedValuesPerMixer +
        kStereoValues + ((output % kMixerChannels) / 2) * kStereoMixSize + field;
}

constexpr int monoPairedValue(int output, int inputPair)
{
    return (output / kMixerChannels) * kSavedValuesPerMixer +
        kMonoPairedValues + (output % kMixerChannels) * kMixerPairs + inputPair;
}

constexpr uint8_t macroLevel(int level)
{
    if (level <= kMacroMuteDb)
        return 0;
    if (level >= -24)
        return 55 + 2 * (std::min(level, kMaxDb) + 24);
    // The vendor maps -72..-24 dB to macro values 1..55.
    return 1 + ((level + 72) * 54 + 24) / 48;
}

struct Route {
    const char* name;
    uint8_t code;
};

// The physical jack numbers are translated to the ES-9's routing codes.
constexpr Route kMixerSources[] = {
    { "Input 1", 0x78 }, { "Input 2", 0x79 }, { "Input 3", 0x76 }, { "Input 4", 0x75 },
    { "Input 5", 0x74 }, { "Input 6", 0x7b }, { "Input 7", 0x7a }, { "Input 8", 0x77 },
    { "Input 9", 0x73 }, { "Input 10", 0x72 }, { "Input 11", 0x7d }, { "Input 12", 0x7c },
    { "Input 13", 0x7e }, { "Input 14", 0x7f },
    { "Bus 1", 0x60 }, { "Bus 2", 0x61 }, { "Bus 3", 0x62 }, { "Bus 4", 0x63 },
    { "Bus 5", 0x64 }, { "Bus 6", 0x65 }, { "Bus 7", 0x66 }, { "Bus 8", 0x67 },
    { "Bus 9", 0x68 }, { "Bus 10", 0x69 }, { "Bus 11", 0x6a }, { "Bus 12", 0x6b },
    { "Bus 13", 0x6c }, { "Bus 14", 0x6d }, { "Bus 15", 0x6e }, { "Bus 16", 0x6f },
    { "USB 1", 0x00 }, { "USB 2", 0x01 }, { "USB 3", 0x02 }, { "USB 4", 0x03 },
    { "USB 5", 0x04 }, { "USB 6", 0x05 }, { "USB 7", 0x06 }, { "USB 8", 0x07 },
    { "USB 9", 0x10 }, { "USB 10", 0x11 }, { "USB 11", 0x12 }, { "USB 12", 0x13 },
    { "USB 13", 0x14 }, { "USB 14", 0x15 }, { "USB 15", 0x16 }, { "USB 16", 0x17 },
    { "Mixer A Out 1", 0x20 }, { "Mixer A Out 2", 0x21 }, { "Mixer A Out 3", 0x22 }, { "Mixer A Out 4", 0x23 },
    { "Mixer A Out 5", 0x24 }, { "Mixer A Out 6", 0x25 }, { "Mixer A Out 7", 0x26 }, { "Mixer A Out 8", 0x27 },
    { "S/PDIF L", 0x30 }, { "S/PDIF R", 0x31 },
};

constexpr Route kMixerDestinations[] = {
    { "Main Out L", 0x06 }, { "Main Out R", 0x07 }, { "Phones L", 0x0c }, { "Phones R", 0x0d },
    { "Output 1", 0x08 }, { "Output 2", 0x09 }, { "Output 3", 0x04 }, { "Output 4", 0x05 },
    { "Output 5", 0x02 }, { "Output 6", 0x03 }, { "Output 7", 0x0b }, { "Output 8", 0x0a },
    { "ES-5 L", 0x0e }, { "ES-5 R", 0x0f },
    { "Bus 1", 0x10 }, { "Bus 2", 0x11 }, { "Bus 3", 0x12 }, { "Bus 4", 0x13 },
    { "Bus 5", 0x14 }, { "Bus 6", 0x15 }, { "Bus 7", 0x16 }, { "Bus 8", 0x17 },
    { "Bus 9", 0x18 }, { "Bus 10", 0x19 }, { "Bus 11", 0x1a }, { "Bus 12", 0x1b },
    { "Bus 13", 0x1c }, { "Bus 14", 0x1d }, { "Bus 15", 0x1e }, { "Bus 16", 0x1f },
};

template <typename Value, std::size_t Count>
consteval auto routeValues(const Route (&routes)[Count], Value Route::* member)
{
    std::array<Value, Count> values{};
    for (std::size_t route = 0; route < Count; ++route)
        values[route] = routes[route].*member;
    return values;
}

constexpr auto kSourceNames = routeValues(kMixerSources, &Route::name);
constexpr auto kSourceCodes = routeValues(kMixerSources, &Route::code);
constexpr auto kDestinationNames = routeValues(kMixerDestinations, &Route::name);
constexpr auto kDestinationCodes = routeValues(kMixerDestinations, &Route::code);

using SourceLabel = std::array<char, sizeof("Mixer A Out 7/8 Level")>;

constexpr SourceLabel sourceLabel(std::string_view source, std::string_view suffix, std::string_view partner = {})
{
    SourceLabel label{};
    std::size_t length = 0;
    for (char c : source)
        label.at(length++) = c;
    if (!partner.empty()) {
        label.at(length++) = '/';
        for (char c : partner.substr(partner.find_last_of(' ') + 1))
            label.at(length++) = c;
    }
    for (char c : suffix)
        label.at(length++) = c;
    label.at(length) = 0;
    return label;
}

constexpr auto kSourceLevelLabels = [] {
    std::array<SourceLabel, kSourceNames.size()> labels{};
    for (std::size_t source = 0; source < labels.size(); ++source)
        labels[source] = sourceLabel(kSourceNames[source], " Level");
    return labels;
}();

constexpr auto kSourcePanLabels = [] {
    std::array<SourceLabel, kSourceNames.size()> labels{};
    for (std::size_t source = 0; source < labels.size(); ++source)
        labels[source] = sourceLabel(kSourceNames[source], " Pan");
    return labels;
}();

constexpr auto kLinkedSourceLabels = [] {
    std::array<SourceLabel, kFirstMixer2Link> labels{};
    for (std::size_t pair = 0; pair < labels.size(); ++pair)
        labels[pair] = sourceLabel(kSourceNames[2 * pair], " Level", kSourceNames[2 * pair + 1]);
    return labels;
}();

constexpr auto kDestinationTitles = [] {
    std::array<std::array<char, sizeof("  Main Out L")>, kDestinationNames.size()> titles{};
    for (std::size_t route = 0; route < titles.size(); ++route) {
        auto& title = titles[route];
        title[0] = title[1] = ' ';
        const char* name = kDestinationNames[route];
        std::size_t character = 0;
        for (; name[character] != '\0'; ++character)
            title.at(character + 2) = name[character];
        title.at(character + 2) = '\0';
    }
    return titles;
}();

template <std::size_t Count>
constexpr _NT_parameter routeParameter(const char* name, const std::array<const char*, Count>& labels, int16_t defaultRoute)
{
    return { name, 0, Count - 1, defaultRoute, kNT_unitEnum, kNT_scalingNone, labels.data() };
}

constexpr const char* kOffOn[] = { "Off", "On" };
constexpr const char* kMixInputNames[kMixerChannels] = {
    "Input 1", "Input 2", "Input 3", "Input 4", "Input 5", "Input 6", "Input 7", "Input 8",
};
constexpr auto kRoutingSlotNames = [] {
    using Label = std::array<char, sizeof("Mixer A Out 8")>;
    std::array<std::array<Label, 2 * kMixerChannels>, kNumMixers> names{};
    for (int mixer = 0; mixer < kNumMixers; ++mixer) {
        for (int slot = 0; slot < 2 * kMixerChannels; ++slot) {
            const std::string_view pattern = slot < kMixerChannels ? "Mixer A In 1" : "Mixer A Out 1";
            auto& name = names[mixer][slot];
            std::copy(pattern.begin(), pattern.end(), name.begin());
            name[6] += mixer;
            name[pattern.size() - 1] += slot % kMixerChannels;
        }
    }
    return names;
}();
constexpr auto kUsbSlotNames = [] {
    using Label = std::array<char, sizeof("USB Out 16")>;
    std::array<Label, kUsbRoutingParams> names{};
    for (int slot = 0; slot < kUsbRoutingParams; ++slot) {
        const std::string_view prefix = slot < kUsbChannels ? "USB In " : "USB Out ";
        auto& name = names[slot];
        auto digit = std::copy(prefix.begin(), prefix.end(), name.begin());
        const int channel = slot % kUsbChannels + 1;
        if (channel >= 10)
            *digit++ = '1';
        *digit = '0' + channel % 10;
    }
    return names;
}();
constexpr const char* kStereoInputNames[kMixerChannels] = {
    "Input 1 Level", "Input 2 Level", "Input 3 Level", "Input 4 Level",
    "Input 5 Level", "Input 6 Level", "Input 7 Level", "Input 8 Level",
};
constexpr const char* kStereoPanNames[kMixerChannels] = {
    "Input 1 Pan", "Input 2 Pan", "Input 3 Pan", "Input 4 Pan",
    "Input 5 Pan", "Input 6 Pan", "Input 7 Pan", "Input 8 Pan",
};
constexpr const char* kPairedLevelNames[kMixerPairs] = {
    "Input 1/2 Level", "Input 3/4 Level", "Input 5/6 Level", "Input 7/8 Level",
};
constexpr const char* kLinkNames[kNumLinks] = {
    "Inputs 1/2", "Inputs 3/4", "Inputs 5/6", "Inputs 7/8", "Inputs 9/10", "Inputs 11/12", "Inputs 13/14",
    "Bus 1/2", "Bus 3/4", "Bus 5/6", "Bus 7/8", "Bus 9/10", "Bus 11/12", "Bus 13/14", "Bus 15/16",
    "USB 1/2", "USB 3/4", "USB 5/6", "USB 7/8", "USB 9/10", "USB 11/12", "USB 13/14", "USB 15/16",
    "Mixer A Out 1/2", "Mixer A Out 3/4", "Mixer A Out 5/6", "Mixer A Out 7/8",
    "Mixer B Out 1/2", "Mixer B Out 3/4", "Mixer B Out 5/6", "Mixer B Out 7/8",
};
constexpr auto kLinkParameters = [] {
    std::array<uint8_t, kNumLinks> parameters{};
    for (int link = 0; link < kNumLinks; ++link)
        parameters[link] = kFirstLink + link;
    return parameters;
}();

constexpr _NT_parameter kBaseParameters[] = {
    { "Arm", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kOffOn },
    { "MIDI Thru", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kOffOn },
    { "Mix Smoothing", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kOffOn },
    // ES-9 hardware pairs, in the bit order used by the official configurator.
    { "Inputs 1/2",   0, 1, 1, kNT_unitEnum, kNT_scalingNone, kOffOn },
    { "Inputs 3/8",   0, 1, 1, kNT_unitEnum, kNT_scalingNone, kOffOn },
    { "Inputs 4/5",   0, 1, 1, kNT_unitEnum, kNT_scalingNone, kOffOn },
    { "Inputs 6/7",   0, 1, 1, kNT_unitEnum, kNT_scalingNone, kOffOn },
    { "Inputs 9/10",  0, 1, 1, kNT_unitEnum, kNT_scalingNone, kOffOn },
    { "Inputs 11/12", 0, 1, 1, kNT_unitEnum, kNT_scalingNone, kOffOn },
    { "Inputs 13/14", 0, 1, 1, kNT_unitEnum, kNT_scalingNone, kOffOn },
};
static_assert(ARRAY_SIZE(kBaseParameters) == kFirstLink);

constexpr _NT_parameter valueDefinition(int value)
{
    if (value == kUnused)
        return { "Unused", 0, 0, 0, kNT_unitNone, kNT_scalingNone, nullptr };
    const bool mixer1 = value < kSavedValuesPerMixer;
    value %= kSavedValuesPerMixer;
    if (value >= kMonoPairedValues) {
        const int channel = value - kMonoPairedValues;
        const int pair = channel % kMixerPairs;
        const int16_t level = mixer1 && channel / kMixerPairs < 4 && pair == 0 ? 0 : kMacroMuteDb;
        return { kPairedLevelNames[pair], kMacroMuteDb, kMaxDb, level, kNT_unitDb_minInf, kNT_scalingNone, nullptr };
    }
    if (value >= kStereoValues) {
        const int channel = value - kStereoValues;
        const int field = channel % kStereoMixSize;
        const bool mainOrPhones = mixer1 && channel / kStereoMixSize < 2;
        if (field >= kStereoMonoFields) {
            const int pair = field - kStereoMonoFields;
            const int16_t level = mainOrPhones && pair == 0 ? 0 : kMacroMuteDb;
            return { kPairedLevelNames[pair], kMacroMuteDb, kMaxDb, level, kNT_unitDb_minInf, kNT_scalingNone, nullptr };
        }
        const int input = field / 2;
        if (field & 1)
            return { kStereoPanNames[input], -63, 63, 0, kNT_unitHasStrings, kNT_scalingNone, nullptr };
        const int16_t level = mainOrPhones && input < 2 ? 0 : kMacroMuteDb;
        return { kStereoInputNames[input], kMacroMuteDb, kMaxDb, level, kNT_unitDb_minInf, kNT_scalingNone, nullptr };
    }
    const int input = value % kMixerChannels;
    const int16_t level = mixer1 && value / kMixerChannels < 4 && input < 2 ? 0 : kMacroMuteDb;
    return { kMixInputNames[input], kMacroMuteDb, kMaxDb, level, kNT_unitDb_minInf, kNT_scalingNone, nullptr };
}

constexpr auto kParameterDefaults = [] {
    std::array<_NT_parameter, kNumParameters> parameters{};
    std::copy(std::begin(kBaseParameters), std::end(kBaseParameters), parameters.begin());
    for (int link = 0; link < kNumLinks; ++link) {
        const int outputPair = link - kFirstOutputLink;
        const int16_t defaultOn = outputPair >= 0 && outputPair % kMixerPairs < 2;
        parameters[kLinkParameters[link]] = {
            kLinkNames[link], 0, 1, defaultOn, kNT_unitEnum, kNT_scalingNone, kOffOn,
        };
    }
    constexpr uint8_t usbOutputCodes[kUsbChannels] = {
        0x1f, 0x1f, 0x1f, 0x1f, 0x1f, 0x1f, 0x0e, 0x0f,
        0x08, 0x09, 0x04, 0x05, 0x02, 0x03, 0x0b, 0x0a,
    };
    for (int channel = 0; channel < kUsbChannels; ++channel) {
        const int source = channel < 14 ? channel : kSourceNames.size() - (kUsbChannels - channel);
        const auto destination = std::find(kDestinationCodes.begin(), kDestinationCodes.end(), usbOutputCodes[channel]);
        parameters[kUsbInput1 + channel] = routeParameter(kUsbSlotNames[channel].data(), kSourceNames, source);
        parameters[kUsbOutput1 + channel] = routeParameter(kUsbSlotNames[kUsbChannels + channel].data(),
            kDestinationNames, destination - kDestinationCodes.begin());
    }
    constexpr int mixer2Sources[] = { 8, 9, 10, 11, 12, 13, kSourceNames.size() - 2, kSourceNames.size() - 1 };
    for (int mixer = 0; mixer < kNumMixers; ++mixer) {
        for (int channel = 0; channel < kMixerChannels; ++channel) {
            const auto& names = kRoutingSlotNames[mixer];
            const int source = mixer == 0 ? channel : mixer2Sources[channel];
            parameters[mixerInputStart(mixer) + channel] = routeParameter(names[channel].data(), kSourceNames, source);
            parameters[mixerOutputStart(mixer) + channel] =
                routeParameter(names[kMixerChannels + channel].data(), kDestinationNames, channel);
        }
    }
    for (int output = 0; output < kTotalOutputs; ++output) {
        for (int input = 0; input < kMixerChannels; ++input) {
            const int p = mixFirstParameter(output) + input;
            parameters[p] = valueDefinition(monoValue(output, input));
            parameters[p].name = kSourceNames[parameters[mixerInputStart(output / kMixerChannels) + input].def];
            // Accept either level or pan until the stored routing is available.
            parameters[p].max = 63;
        }
    }
    return parameters;
}();

constexpr auto kSavedDefaults = [] {
    std::array<int16_t, kNumSavedValues> values{};
    for (int value = 0; value < kNumSavedValues; ++value)
        values[value] = valueDefinition(value).def;
    return values;
}();

constexpr uint8_t kGeneralParameters[] = { kArm, kMidiThru, kMixSmoothing };
constexpr uint8_t kDcParameters[] = {
    kDcBlocking1, kDcBlocking1 + 1, kDcBlocking1 + 2, kDcBlocking1 + 3,
    kDcBlocking1 + 4, kDcBlocking1 + 5, kDcBlocking1 + 6,
};
constexpr auto kUsbParameters = [] {
    std::array<uint8_t, kUsbRoutingParams> parameters{};
    for (int p = 0; p < kUsbRoutingParams; ++p)
        parameters[p] = kUsbInput1 + p;
    return parameters;
}();
constexpr auto kRoutingParameters = [] {
    std::array<std::array<uint8_t, 2 * kMixerChannels>, kNumMixers> parameters{};
    for (int mixer = 0; mixer < kNumMixers; ++mixer) {
        for (int channel = 0; channel < kMixerChannels; ++channel) {
            parameters[mixer][channel] = mixerInputStart(mixer) + channel;
            parameters[mixer][kMixerChannels + channel] = mixerOutputStart(mixer) + channel;
        }
    }
    return parameters;
}();
constexpr const char* kRoutingNames[] = { "Mixer A Routing", "Mixer B Routing" };
constexpr uint8_t kRoutingPageGroup = 22;
constexpr int kFirstRoutingPage = 4;
constexpr int kMaxPages = kFirstRoutingPage + kNumMixers + kTotalOutputs;

enum ConfigChange : uint32_t {
    kDcChanged = 1u << 0,
    kInputRoutesChanged = 1u << 1,
    kOutputRoutesChanged = 1u << 2,
    kLinksChanged = 1u << 3,
    kRefreshMix = 1u << 4,
    kArmTurnedOff = 1u << 5,
    kOptionsChanged = 1u << 6,
    kRefreshAllLinks = 1u << 7,
    kMixer2InputRoutesChanged = 1u << 8,
    kMixer2OutputRoutesChanged = 1u << 9,
    kRefreshMixer2 = 1u << 10,
    kUsbInputBank1Changed = 1u << 11,
    kUsbInputBank2Changed = 1u << 12,
    kUsbOutputBank1Changed = 1u << 13,
    kUsbOutputBank2Changed = 1u << 14,
    kSmoothingChanged = 1u << 15,
};
constexpr uint32_t kUsbRouteChanges[] = {
    kUsbInputBank1Changed, kUsbInputBank2Changed, kUsbOutputBank1Changed, kUsbOutputBank2Changed,
};
constexpr uint32_t kInputRouteChanges[] = { kInputRoutesChanged, kMixer2InputRoutesChanged };
constexpr uint32_t kOutputRouteChanges[] = { kOutputRoutesChanged, kMixer2OutputRoutesChanged };
constexpr uint32_t kMixRefreshes[] = { kRefreshMix, kRefreshMixer2 };
constexpr uint32_t kFullSettings = kOptionsChanged | kDcChanged | kInputRoutesChanged | kOutputRoutesChanged |
    kMixer2InputRoutesChanged | kMixer2OutputRoutesChanged | kRefreshAllLinks | kRefreshMix | kRefreshMixer2 |
    kUsbInputBank1Changed | kUsbInputBank2Changed | kUsbOutputBank1Changed | kUsbOutputBank2Changed | kSmoothingChanged;

enum class ArmState : uint8_t { Starting, Off, On };

struct Controller : _NT_algorithm {
    std::array<_NT_parameter, kNumParameters> definitions = kParameterDefaults;
    std::array<int16_t, kNumSavedValues> savedValues = kSavedDefaults;
    std::array<uint16_t, kTotalOutputs * kMixerChannels> bindings{};
    uint32_t effectiveLinks = 0;
    bool updatingLayout = false;
    _NT_parameterPage pages[kMaxPages] = {
        { .name = "General", .numParams = ARRAY_SIZE(kGeneralParameters), .params = kGeneralParameters },
        { .name = "DC Blocking", .numParams = ARRAY_SIZE(kDcParameters), .params = kDcParameters },
        { .name = "Stereo Links", .numParams = kLinkParameters.size(), .params = kLinkParameters.data() },
        { .name = "USB Routing", .numParams = kUsbParameters.size(), .params = kUsbParameters.data() },
    };
    _NT_parameterPages pageDefinitions{ kMaxPages, pages };
    uint8_t monoPageIndices[kTotalOutputs][kMixerChannels]{};
    uint8_t stereoPageIndices[kTotalOutputs / 2][kStereoMonoFields]{};
    char stereoPageTitles[kTotalOutputs / 2][2 * sizeof("Main Out L") + 3]{};
    std::atomic<uint32_t> configChanges{0};
    std::atomic<uint32_t> mixChanges[kTotalOutputs]{};
    uint32_t pendingConfig = 0;
    uint32_t pendingLinks = 0;
    uint32_t sentLinks = 0;
    uint32_t framesUntilSend = 0;
    uint8_t nextSmoothingMix = kTotalOutputs;
    uint8_t nextMixOutput = 0;
    uint8_t nextMixField[kTotalOutputs]{};
    ArmState armState = ArmState::Starting;
    uint8_t message[6 + kMixerChannels] = { 0xf0, 0x00, 0x21, 0x27, 0x19 };
};
static_assert(std::atomic<uint32_t>::is_always_lock_free);

int parameterValue(const int16_t* values, int parameter)
{
    return values ? values[parameter] : kParameterDefaults[parameter].def;
}

int routingChoice(const int16_t* values, int parameter)
{
    const auto value = static_cast<unsigned>(parameterValue(values, parameter));
    const auto& definition = kParameterDefaults[parameter];
    return value <= static_cast<unsigned>(definition.max) ? value : definition.def;
}

int inputSource(const int16_t* values, int mixer, int input)
{
    return routingChoice(values, mixerInputStart(mixer) + input);
}

int outputDestination(const int16_t* values, int output)
{
    return routingChoice(values, mixerOutputStart(output / kMixerChannels) + output % kMixerChannels);
}

int inputLink(const int16_t* values, int mixer, int pair)
{
    const int parameter = mixerInputStart(mixer) + 2 * pair;
    const auto left = static_cast<unsigned>(parameterValue(values, parameter));
    const auto right = static_cast<unsigned>(parameterValue(values, parameter + 1));
    // Sources appear in link-flag order, followed by S/PDIF with no link flag.
    return left < 2 * kFirstMixer2Link && !(left & 1) && right == left + 1 ? static_cast<int>(left / 2) : -1;
}

bool stereoInput(const Controller& controller, int mixer, int pair)
{
    const int link = inputLink(controller.v, mixer, pair);
    return link >= 0 && (controller.effectiveLinks & (1u << link));
}

bool stereoOutput(const int16_t* values, int output)
{
    return parameterValue(values, kLinkParameters[kFirstOutputLink + output / 2]) != 0;
}

void stereoTitle(char* title, const int16_t* values, int output)
{
    const char* left = kDestinationNames[outputDestination(values, output)];
    const char* right = kDestinationNames[outputDestination(values, output + 1)];
    std::size_t stem = 0;
    for (std::size_t common = 0; left[common] && left[common] == right[common]; ++common) {
        if (left[common] == ' ')
            stem = common + 1;
    }
    title[0] = title[1] = ' ';
    title += 2;
    while (*left)
        *title++ = *left++;
    *title++ = '/';
    right += stem;
    while (*right)
        *title++ = *right++;
    *title = '\0';
}

void saveBoundValues(Controller& controller, const _NT_slot& slot)
{
    const auto offset = NT_parameterOffset();
    for (int field = 0; field < kTotalOutputs * kMixerChannels; ++field) {
        const int value = controller.bindings[field];
        if (value != kUnused)
            controller.savedValues[value] = slot.parameterPresetValue(offset + mixParameter(field));
    }
}

void bindParameter(Controller& controller, int index, int parameter, uint16_t value, const char* name)
{
    auto& binding = controller.bindings[mixSlot(parameter)];
    auto& definition = controller.definitions[parameter];
    const bool valueChanged = binding != value;
    if (!valueChanged && (!name || definition.name == name))
        return;
    if (valueChanged) {
        binding = value;
        definition = valueDefinition(value);
    }
    if (name)
        definition.name = name;
    if (index >= 0) {
        NT_updateParameterDefinition(index, parameter);
        if (valueChanged && value != kUnused)
            NT_setParameterFromAudio(index, NT_parameterOffset() + parameter, controller.savedValues[value]);
    }
}

uint32_t linkStates(const int16_t* values)
{
    uint32_t links = 0;
    for (int link = 0; link < kNumLinks; ++link) {
        if (parameterValue(values, kLinkParameters[link]))
            links |= 1u << link;
    }
    return links;
}

int rebuildMixerPages(Controller& controller, int index, int mixer, int page)
{
    constexpr uint8_t monoPageGroup = 20;
    constexpr uint8_t stereoPageGroup = 21;
    const auto* values = index >= 0 ? controller.v : nullptr;

    const auto& routing = kRoutingParameters[mixer];
    controller.pages[page++] = {
        .name = kRoutingNames[mixer], .numParams = 2 * kMixerChannels,
        .group = kRoutingPageGroup, .params = routing.data(),
    };
    const int firstOutput = mixer * kMixerChannels;
    for (int output = firstOutput; output < firstOutput + kMixerChannels; output += 2) {
        if (!stereoOutput(values, output)) {
            for (int monoOutput = output; monoOutput <= output + 1; ++monoOutput) {
                auto& indices = controller.monoPageIndices[monoOutput];
                uint8_t count = 0;
                for (int input = 0; input < kMixerChannels; ++input) {
                    const bool linked = values && stereoInput(controller, mixer, input / 2);
                    const int parameter = mixFirstParameter(monoOutput) + input;
                    const int value = !linked ? monoValue(monoOutput, input) :
                        ((input & 1) ? kUnused : monoPairedValue(monoOutput, input / 2));
                    const int source = inputSource(values, mixer, input);
                    const char* name = !linked ? kSourceNames[source] :
                        (value == kUnused ? nullptr : kLinkedSourceLabels[source / 2].data());
                    bindParameter(controller, index, parameter, value, name);
                    if (value != kUnused)
                        indices[count++] = parameter;
                }
                controller.pages[page++] = {
                    .name = kDestinationTitles[outputDestination(values, monoOutput)].data(), .numParams = count,
                    .group = monoPageGroup, .params = indices,
                };
            }
            continue;
        }

        auto& indices = controller.stereoPageIndices[output / 2];
        uint8_t count = 0;
        for (int field = 0; field < kStereoMonoFields; ++field) {
            const int inputPair = field / 4;
            const bool linked = stereoInput(controller, mixer, inputPair);
            const int value = !linked ? stereoValue(output, field) :
                ((field % 4) ? kUnused : stereoValue(output, kStereoMonoFields + inputPair));
            const int parameter = mixFirstParameter(output) + field;
            const int source = inputSource(values, mixer, field / 2);
            const char* name = value == kUnused ? nullptr :
                (linked ? kLinkedSourceLabels[source / 2].data() :
                 ((field & 1) ? kSourcePanLabels[source].data() : kSourceLevelLabels[source].data()));
            bindParameter(controller, index, parameter, value, name);
            if (value != kUnused)
                indices[count++] = parameter;
        }
        auto& title = controller.stereoPageTitles[output / 2];
        stereoTitle(title, values, output);
        controller.pages[page++] = {
            .name = title, .numParams = count, .group = stereoPageGroup, .params = indices,
        };
    }
    return page;
}

void rebuildMixPages(Controller& controller, int index)
{
    int page = kFirstRoutingPage;
    for (int mixer = 0; mixer < kNumMixers; ++mixer)
        page = rebuildMixerPages(controller, index, mixer, page);
    controller.pageDefinitions.numPages = page;
    if (index >= 0)
        NT_updateParameterPages(index);
}

void updateLayout(Controller& controller, bool saveValues)
{
    _NT_slot slot;
    const int index = NT_algorithmIndex(&controller);
    if (index < 0 || (saveValues && !NT_getSlot(slot, index)))
        return;
    controller.updatingLayout = true;
    if (saveValues)
        saveBoundValues(controller, slot);
    else
        controller.bindings.fill(kUnbound);
    rebuildMixPages(controller, index);
    controller.updatingLayout = false;
}

_NT_DRAM_SECTION
void calculateRequirements(_NT_algorithmRequirements& requirements, const int32_t*)
{
    requirements = {};
    requirements.numParameters = kNumParameters;
    requirements.sram = sizeof(Controller);
}

_NT_DRAM_SECTION
_NT_algorithm* construct(const _NT_algorithmMemoryPtrs& memory, const _NT_algorithmRequirements&, const int32_t*)
{
    auto* controller = new (memory.sram) Controller{};
    controller->parameters = controller->definitions.data();
    controller->parameterPages = &controller->pageDefinitions;
    controller->bindings.fill(kUnused);
    rebuildMixPages(*controller, -1);
    controller->definitions = kParameterDefaults;
    return controller;
}

void transmit(Controller& controller, uint32_t length)
{
    NT_sendMidiSysEx(kNT_destinationBreakout, controller.message, length, true);
}

void sendOptions(Controller& controller)
{
    constexpr uint8_t mixer2 = 1u << 0;
    constexpr uint8_t midiThru = 1u << 1;
    controller.message[5] = 0x32;
    controller.message[6] = mixer2 | (controller.v[kMidiThru] ? midiThru : 0);
    transmit(controller, 7);
}

void sendDcBlocking(Controller& controller)
{
    uint8_t mask = 0;
    for (int pair = 0; pair < kDcBlockingPairs; ++pair)
        mask |= (controller.v[kDcBlocking1 + pair] != 0) << pair;
    controller.message[5] = 0x31;
    controller.message[6] = mask;
    transmit(controller, 7);
}

void sendRouting(Controller& controller, int dsp, int first, bool inputs)
{
    controller.message[5] = (inputs ? 0x40 : 0x50) + dsp;
    const auto* codes = inputs ? kSourceCodes.data() : kDestinationCodes.data();
    for (int channel = 0; channel < kMixerChannels; ++channel)
        controller.message[6 + channel] = codes[routingChoice(controller.v, first + channel)];
    transmit(controller, 6 + kMixerChannels);
}

uint32_t mixerLinkMask(const int16_t* values, int mixer)
{
    uint32_t links = ((1u << kMixerPairs) - 1) << (kFirstOutputLink + mixer * kMixerPairs);
    for (int pair = 0; pair < kMixerPairs; ++pair) {
        const int link = inputLink(values, mixer, pair);
        if (link >= 0)
            links |= 1u << link;
    }
    return links;
}

void sendNextLink(Controller& controller)
{
    const int link = std::countr_zero(controller.pendingLinks);
    const uint32_t bit = 1u << link;
    controller.pendingLinks &= ~bit;
    controller.message[5] = 0x33;
    // ES-9 link ID 7 is unused between the analogue and bus flags.
    controller.message[6] = link + (link >= 7);
    const bool enabled = (controller.effectiveLinks & bit) != 0;
    if (enabled)
        controller.sentLinks |= bit;
    else
        controller.sentLinks &= ~bit;
    controller.message[7] = enabled;
    transmit(controller, 8);
}

uint32_t activeMixFields(const Controller& controller, int output)
{
    const bool stereo = stereoOutput(controller.v, output);
    if (stereo && (output & 1))
        return 0;
    const int fieldsPerPair = stereo ? 4 : 2;
    const uint32_t rightFields = stereo ? 0xcu : 0x2u;
    uint32_t fields = (1u << (fieldsPerPair * kMixerPairs)) - 1;
    for (int pair = 0; pair < kMixerPairs; ++pair) {
        if (stereoInput(controller, output / kMixerChannels, pair))
            fields &= ~(rightFields << (fieldsPerPair * pair));
    }
    return fields;
}

void sendMacroMixValue(Controller& controller, int output, int input, uint8_t value)
{
    auto* message = controller.message;
    message[5] = 0x34;
    message[6] = output * kMixerChannels + input;
    message[7] = value;
    transmit(controller, 8);
}

void sendNextSmoothing(Controller& controller)
{
    controller.message[5] = 0x3a;
    controller.message[6] = controller.nextSmoothingMix++;
    controller.message[7] = controller.v[kMixSmoothing] != 0;
    transmit(controller, 8);
}

void sendMixField(Controller& controller, int output, int field)
{
    const auto* values = controller.v;
    const int first = mixFirstParameter(output);
    if (!stereoOutput(values, output)) {
        sendMacroMixValue(controller, output, field, macroLevel(values[first + field]));
        return;
    }

    const int input = field / 2;
    const bool linked = stereoInput(controller, output / kMixerChannels, input / 2);
    if ((field & 1) == 0) {
        const int pan = linked ? 0 : std::clamp<int>(values[first + 2 * input + 1], -63, 63);
        sendMacroMixValue(controller, output + 1, input, 64 + pan);
    } else {
        sendMacroMixValue(controller, output, input, macroLevel(values[first + 2 * input]));
    }
}

bool sendNextMixField(Controller& controller)
{
    for (int checked = 0; checked < kTotalOutputs; ++checked) {
        const int output = (controller.nextMixOutput + checked) % kTotalOutputs;
        auto& changes = controller.mixChanges[output];
        const uint32_t dirty = changes.load(std::memory_order_acquire);
        if (dirty == 0)
            continue;
        const uint32_t active = activeMixFields(controller, output);
        const uint32_t fields = dirty & active;
        if (fields == 0) {
            changes.fetch_and(active, std::memory_order_relaxed);
            continue;
        }
        const int next = controller.nextMixField[output];
        const int field = (std::countr_zero(std::rotr(fields, next)) + next) % 32;
        changes.fetch_and(~(1u << field), std::memory_order_acq_rel);
        controller.nextMixOutput = (output + 1) % kTotalOutputs;
        controller.nextMixField[output] = (field + 1) % kStereoMonoFields;
        sendMixField(controller, output, field);
        return true;
    }
    return false;
}

bool sendNext(Controller& controller)
{
    controller.pendingConfig |= controller.configChanges.exchange(0, std::memory_order_acquire);
    if (controller.pendingConfig & kArmTurnedOff) {
        controller.pendingConfig = kFullSettings;
        controller.pendingLinks = 0;
    }
    if (controller.pendingConfig & kOptionsChanged) {
        controller.pendingConfig &= ~kOptionsChanged;
        sendOptions(controller);
        return true;
    }
    if (controller.pendingConfig & kDcChanged) {
        controller.pendingConfig &= ~kDcChanged;
        sendDcBlocking(controller);
        return true;
    }
    for (int bank = 0; bank < int(ARRAY_SIZE(kUsbRouteChanges)); ++bank) {
        if (controller.pendingConfig & kUsbRouteChanges[bank]) {
            controller.pendingConfig &= ~kUsbRouteChanges[bank];
            sendRouting(controller, bank % 2, kUsbInput1 + bank * kMixerChannels, bank < 2);
            return true;
        }
    }
    for (int mixer = 0; mixer < kNumMixers; ++mixer) {
        if (controller.pendingConfig & (kInputRouteChanges[mixer] | kOutputRouteChanges[mixer])) {
            const bool inputs = (controller.pendingConfig & kInputRouteChanges[mixer]) != 0;
            controller.pendingConfig &= ~(inputs ? kInputRouteChanges[mixer] : kOutputRouteChanges[mixer]);
            sendRouting(controller, 2 + mixer, inputs ? mixerInputStart(mixer) : mixerOutputStart(mixer), inputs);
            return true;
        }
    }
    if (controller.pendingConfig & (kRefreshAllLinks | kLinksChanged)) {
        const bool all = (controller.pendingConfig & kRefreshAllLinks) != 0;
        const uint32_t changed = controller.effectiveLinks ^ controller.sentLinks;
        controller.pendingLinks |= all ? kAllLinkBits : changed;
        controller.pendingConfig &= ~(kRefreshAllLinks | kLinksChanged);
    }
    if (controller.pendingLinks) {
        sendNextLink(controller);
        return true;
    }
    if (controller.pendingConfig & kSmoothingChanged) {
        controller.pendingConfig &= ~kSmoothingChanged;
        controller.nextSmoothingMix = 0;
    }
    if (controller.nextSmoothingMix < kTotalOutputs) {
        sendNextSmoothing(controller);
        return true;
    }
    for (int mixer = 0; mixer < kNumMixers; ++mixer) {
        if (!(controller.pendingConfig & kMixRefreshes[mixer]))
            continue;
        controller.pendingConfig &= ~kMixRefreshes[mixer];
        const int first = mixer * kMixerChannels;
        for (int output = first; output < first + kMixerChannels; ++output) {
            controller.nextMixField[output] = 0;
            controller.mixChanges[output].store(activeMixFields(controller, output), std::memory_order_relaxed);
        }
    }
    return sendNextMixField(controller);
}

void markLevelChange(Controller& controller, int parameter)
{
    const int offset = mixSlot(parameter);
    if (offset < 0 || controller.bindings[offset] == kUnused)
        return;
    const int output = offset / kMixerChannels;
    if (stereoOutput(controller.v, output)) {
        // Stereo slots are ordered level/pan, while a full send queues pan first.
        const int field = (offset % kStereoMonoFields) ^ 1;
        controller.mixChanges[output & ~1].fetch_or(1u << field, std::memory_order_release);
    } else {
        controller.mixChanges[output].fetch_or(1u << (offset % kMixerChannels), std::memory_order_release);
    }
}

void parameterChanged(_NT_algorithm* self, int parameter)
{
    auto& controller = *static_cast<Controller*>(self);
    if (controller.updatingLayout || controller.armState == ArmState::Starting)
        return;
    if (parameter == kArm) {
        if (!self->v[kArm])
            controller.configChanges.fetch_or(kArmTurnedOff, std::memory_order_release);
        return;
    }

    uint32_t changes = 0;
    bool layoutChanged = false;
    if (parameter == kMidiThru) {
        changes = kOptionsChanged;
    } else if (parameter == kMixSmoothing) {
        changes = kSmoothingChanged;
    } else if (parameter >= kDcBlocking1 && parameter < kFirstLink) {
        changes = kDcChanged;
    } else if (parameter >= kFirstLink && parameter < kUsbInput1) {
        const uint32_t previous = controller.effectiveLinks;
        controller.effectiveLinks = linkStates(self->v);
        const uint32_t changed = previous ^ controller.effectiveLinks;
        if (changed) {
            changes = kLinksChanged;
            for (int mixer = 0; mixer < kNumMixers; ++mixer) {
                if (changed & mixerLinkMask(self->v, mixer)) {
                    changes |= kMixRefreshes[mixer];
                    layoutChanged = true;
                }
            }
        }
    } else if (parameter >= kUsbInput1 && parameter < kFirstMixerParameter) {
        changes = kUsbRouteChanges[(parameter - kUsbInput1) / kMixerChannels];
    } else {
        for (int mixer = 0; mixer < kNumMixers; ++mixer) {
            if (parameter >= mixerInputStart(mixer) && parameter < mixerInputStart(mixer) + kMixerChannels) {
                changes = kInputRouteChanges[mixer] | kMixRefreshes[mixer];
                layoutChanged = true;
            } else if (parameter >= mixerOutputStart(mixer) && parameter < mixerOutputStart(mixer) + kMixerChannels) {
                changes = kOutputRouteChanges[mixer];
                layoutChanged = true;
            }
        }
    }
    if (layoutChanged)
        updateLayout(controller, true);
    if (self->v[kArm]) {
        if (changes)
            controller.configChanges.fetch_or(changes, std::memory_order_release);
        else
            markLevelChange(controller, parameter);
    }
}

void step(_NT_algorithm* self, float*, int numFramesBy4)
{
    auto& controller = *static_cast<Controller*>(self);
    const bool armed = self->v[kArm] != 0;
    if (controller.armState == ArmState::Starting) {
        if (NT_algorithmIndex(self) < 0)
            return;
        controller.effectiveLinks = linkStates(self->v);
        updateLayout(controller, false);
        // The next step uses the restored Arm value to decide whether to send.
        controller.armState = ArmState::Off;
        return;
    }
    if (!armed) {
        controller.armState = ArmState::Off;
        return;
    }
    if (controller.armState == ArmState::Off) {
        controller.pendingConfig = kFullSettings;
        controller.pendingLinks = 0;
        controller.armState = ArmState::On;
    }

    const uint32_t frames = 4 * numFramesBy4;
    if (frames < controller.framesUntilSend) {
        controller.framesUntilSend -= frames;
        return;
    }
    controller.framesUntilSend = 0;
    if (sendNext(controller)) {
        // A routing message takes 4.8 ms on the 31.25 kbit/s breakout.
        // Leave room for it on the wire and coalesce edits between sends.
        controller.framesUntilSend = std::max<uint32_t>(1, NT_globals.sampleRate / 200);
    }
}

_NT_DRAM_SECTION
int parameterUiPrefix(_NT_algorithm* self, int parameter, char* buffer)
{
    const int offset = mixSlot(parameter);
    if (offset < 0 || static_cast<const Controller*>(self)->bindings[offset] == kUnused)
        return 0;
    const int output = offset / kMixerChannels;
    const int mixer = output / kMixerChannels;
    const int channel = output % kMixerChannels;
    if (stereoOutput(self->v, output)) {
        constexpr char prefix[] = "Mixer A 1/2 ";
        static_assert(sizeof(prefix) <= kNT_parameterUiPrefixSize);
        std::memcpy(buffer, prefix, sizeof(prefix));
        buffer[6] += mixer;
        buffer[8] += channel & ~1;
        buffer[10] += channel & ~1;
        return sizeof(prefix) - 1;
    }
    constexpr char prefix[] = "Mixer A 1 ";
    std::memcpy(buffer, prefix, sizeof(prefix));
    buffer[6] += mixer;
    buffer[8] += channel;
    return sizeof(prefix) - 1;
}

_NT_DRAM_SECTION
int parameterString(_NT_algorithm* self, int parameter, int value, char* buffer)
{
    if (mixSlot(parameter) < 0 || self->parameters[parameter].unit != kNT_unitHasStrings)
        return 0;
    if (value == 0) {
        std::memcpy(buffer, "Center", sizeof("Center"));
        return sizeof("Center") - 1;
    }
    const int magnitude = value < 0 ? -value : value;
    int length = 0;
    if (magnitude >= 10)
        buffer[length++] = '0' + magnitude / 10;
    buffer[length++] = '0' + magnitude % 10;
    buffer[length++] = value < 0 ? 'L' : 'R';
    buffer[length] = '\0';
    return length;
}

_NT_DRAM_SECTION
void serialiseParameters(_NT_algorithm* self, _NT_jsonStream& stream)
{
    auto& controller = *static_cast<Controller*>(self);
    _NT_slot slot;
    const int index = NT_algorithmIndex(self);
    if (index < 0 || !NT_getSlot(slot, index))
        return;

    const uint32_t offset = NT_parameterOffset();
    stream.addNumber(kPresetVersion);
    stream.openArray();
    for (uint32_t p = 0; p < slot.numParameters(); ++p)
        slot.serialiseParameter(stream, p);
    stream.closeArray();

    // Keep the mode-specific values independently of the host's registered slots.
    stream.openArray();
    for (int key = 0; key < kNumSavedValues; ++key) {
        int16_t value = controller.savedValues[key];
        if (controller.armState != ArmState::Starting) {
            const auto binding = std::find(controller.bindings.begin(), controller.bindings.end(), key);
            if (binding != controller.bindings.end()) {
                const int parameter = mixParameter(binding - controller.bindings.begin());
                value = slot.parameterPresetValue(offset + parameter);
            }
        }
        stream.addNumber(value);
    }
    stream.closeArray();
}

_NT_DRAM_SECTION
bool deserialiseParameters(_NT_algorithm* self, _NT_jsonParse& parse)
{
    auto& controller = *static_cast<Controller*>(self);
    _NT_slot slot;
    const int index = NT_algorithmIndex(self);
    if (index < 0 || !NT_getSlot(slot, index) || !parse.beginArray())
        return false;

    // Validate the layout before loading any positional values, including Arm.
    int version = 0;
    if (!parse.more() || !parse.number(version) || version != kPresetVersion ||
        !parse.more() || !parse.beginArray())
        return false;

    for (uint32_t p = 0; parse.more(); ++p) {
        if (p < slot.numParameters() ? !slot.deserialiseParameter(parse, p) : !parse.skipValue())
            return false;
    }
    if (!parse.more() || !parse.beginArray())
        return false;

    int key = 0;
    while (parse.more()) {
        if (key < kNumSavedValues) {
            int value = 0;
            if (!parse.number(value))
                return false;
            const auto definition = valueDefinition(key);
            controller.savedValues[key] = std::clamp(value, int(definition.min), int(definition.max));
        } else if (!parse.skipValue()) {
            return false;
        }
        ++key;
    }
    while (parse.more()) {
        if (!parse.skipValue())
            return false;
    }
    return true;
}

const _NT_factory kFactory = {
    .guid = NT_MULTICHAR('A', 'T', 'e', '9'),
    .name = "ES-9 Controller",
    .description = "Control your ES-9 from your Disting NT",
    .calculateRequirements = calculateRequirements,
    .construct = construct,
    .parameterChanged = parameterChanged,
    .step = step,
    .tags = kNT_tagUtility,
    .parameterUiPrefix = parameterUiPrefix,
    .parameterString = parameterString,
    .serialiseParameters = serialiseParameters,
    .deserialiseParameters = deserialiseParameters,
};

} // namespace

uintptr_t pluginEntry(_NT_selector selector, uint32_t data)
{
    switch (selector) {
    case kNT_selector_version:
        return kNT_apiVersionCurrent;
    case kNT_selector_numFactories:
        return 1;
    case kNT_selector_factoryInfo:
        return data == 0 ? reinterpret_cast<uintptr_t>(&kFactory) : 0;
    }
    return 0;
}
