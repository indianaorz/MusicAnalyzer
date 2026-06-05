#include "domain/musicgraph.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace musicgraph {

namespace {

struct JsonValue {
    enum class Type {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object
    };

    Type type = Type::Null;
    bool boolValue = false;
    double numberValue = 0.0;
    std::string stringValue;
    std::vector<JsonValue> arrayValue;
    std::map<std::string, JsonValue> objectValue;
};

class JsonParser {
public:
    explicit JsonParser(const std::string& text) : text_(text) {}

    JsonValue parse() {
        auto value = parseValue();
        skipWhitespace();
        if (position_ != text_.size()) {
            throw std::invalid_argument("proposal JSON has trailing content");
        }
        return value;
    }

private:
    const std::string& text_;
    std::size_t position_ = 0;

    void skipWhitespace() {
        while (position_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[position_]))) {
            ++position_;
        }
    }

    char peek() {
        skipWhitespace();
        if (position_ >= text_.size()) {
            throw std::invalid_argument("proposal JSON ended unexpectedly");
        }
        return text_[position_];
    }

    char consume() {
        if (position_ >= text_.size()) {
            throw std::invalid_argument("proposal JSON ended unexpectedly");
        }
        return text_[position_++];
    }

    void expect(char expected) {
        skipWhitespace();
        if (consume() != expected) {
            throw std::invalid_argument(std::string("proposal JSON expected '") + expected + "'");
        }
    }

    bool consumeLiteral(const char* literal) {
        std::size_t start = position_;
        while (*literal) {
            if (position_ >= text_.size() || text_[position_] != *literal) {
                position_ = start;
                return false;
            }
            ++position_;
            ++literal;
        }
        return true;
    }

    JsonValue parseValue() {
        skipWhitespace();
        char c = peek();
        if (c == '{') {
            return parseObject();
        }
        if (c == '[') {
            return parseArray();
        }
        if (c == '"') {
            JsonValue value;
            value.type = JsonValue::Type::String;
            value.stringValue = parseString();
            return value;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            JsonValue value;
            value.type = JsonValue::Type::Number;
            value.numberValue = parseNumber();
            return value;
        }
        if (consumeLiteral("true")) {
            JsonValue value;
            value.type = JsonValue::Type::Bool;
            value.boolValue = true;
            return value;
        }
        if (consumeLiteral("false")) {
            JsonValue value;
            value.type = JsonValue::Type::Bool;
            value.boolValue = false;
            return value;
        }
        if (consumeLiteral("null")) {
            return {};
        }
        throw std::invalid_argument("proposal JSON has invalid value");
    }

    JsonValue parseObject() {
        expect('{');
        JsonValue object;
        object.type = JsonValue::Type::Object;
        skipWhitespace();
        if (peek() == '}') {
            consume();
            return object;
        }
        while (true) {
            skipWhitespace();
            if (peek() != '"') {
                throw std::invalid_argument("proposal JSON object key must be a string");
            }
            std::string key = parseString();
            expect(':');
            object.objectValue[key] = parseValue();
            skipWhitespace();
            char separator = consume();
            if (separator == '}') {
                break;
            }
            if (separator != ',') {
                throw std::invalid_argument("proposal JSON object expected ',' or '}'");
            }
        }
        return object;
    }

    JsonValue parseArray() {
        expect('[');
        JsonValue array;
        array.type = JsonValue::Type::Array;
        skipWhitespace();
        if (peek() == ']') {
            consume();
            return array;
        }
        while (true) {
            array.arrayValue.push_back(parseValue());
            skipWhitespace();
            char separator = consume();
            if (separator == ']') {
                break;
            }
            if (separator != ',') {
                throw std::invalid_argument("proposal JSON array expected ',' or ']'");
            }
        }
        return array;
    }

    std::string parseString() {
        expect('"');
        std::string result;
        while (position_ < text_.size()) {
            char c = consume();
            if (c == '"') {
                return result;
            }
            if (c != '\\') {
                result.push_back(c);
                continue;
            }
            char escaped = consume();
            switch (escaped) {
            case '"': result.push_back('"'); break;
            case '\\': result.push_back('\\'); break;
            case '/': result.push_back('/'); break;
            case 'b': result.push_back('\b'); break;
            case 'f': result.push_back('\f'); break;
            case 'n': result.push_back('\n'); break;
            case 'r': result.push_back('\r'); break;
            case 't': result.push_back('\t'); break;
            case 'u':
                for (int i = 0; i < 4; ++i) {
                    if (position_ >= text_.size() || !std::isxdigit(static_cast<unsigned char>(text_[position_]))) {
                        throw std::invalid_argument("proposal JSON has invalid unicode escape");
                    }
                    ++position_;
                }
                result.push_back('?');
                break;
            default:
                throw std::invalid_argument("proposal JSON has invalid string escape");
            }
        }
        throw std::invalid_argument("proposal JSON string was not closed");
    }

    double parseNumber() {
        std::size_t start = position_;
        if (text_[position_] == '-') {
            ++position_;
        }
        if (position_ >= text_.size()) {
            throw std::invalid_argument("proposal JSON has invalid number");
        }
        if (text_[position_] == '0') {
            ++position_;
        } else {
            if (!std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                throw std::invalid_argument("proposal JSON has invalid number");
            }
            while (position_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                ++position_;
            }
        }
        if (position_ < text_.size() && text_[position_] == '.') {
            ++position_;
            if (position_ >= text_.size() || !std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                throw std::invalid_argument("proposal JSON has invalid number fraction");
            }
            while (position_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                ++position_;
            }
        }
        if (position_ < text_.size() && (text_[position_] == 'e' || text_[position_] == 'E')) {
            ++position_;
            if (position_ < text_.size() && (text_[position_] == '-' || text_[position_] == '+')) {
                ++position_;
            }
            if (position_ >= text_.size() || !std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                throw std::invalid_argument("proposal JSON has invalid number exponent");
            }
            while (position_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                ++position_;
            }
        }
        double value = std::stod(text_.substr(start, position_ - start));
        if (!std::isfinite(value)) {
            throw std::invalid_argument("proposal JSON number must be finite");
        }
        return value;
    }
};

bool nearlyEqual(double a, double b) {
    return std::abs(a - b) <= kBeatEpsilon;
}

bool isGridAligned(double beat, double gridSize) {
    double steps = beat / gridSize;
    return nearlyEqual(steps, std::round(steps));
}

double ceilToGrid(double beat, double gridSize) {
    if (isGridAligned(beat, gridSize)) {
        return std::round(beat / gridSize) * gridSize;
    }
    return std::ceil((beat - kBeatEpsilon) / gridSize) * gridSize;
}

bool isPatternLike(EndpointKind kind) {
    return kind == EndpointKind::CanonicalPattern || kind == EndpointKind::PatternInstance;
}

bool canBelongToFamily(EndpointKind sourceKind, EndpointKind targetKind) {
    if (sourceKind == EndpointKind::Section) {
        return targetKind == EndpointKind::SectionFamily;
    }
    if (sourceKind == EndpointKind::SubsectionSkeleton) {
        return targetKind == EndpointKind::SectionFamily
            || targetKind == EndpointKind::VariationFamily
            || targetKind == EndpointKind::CallResponseGroup;
    }
    if (isPatternLike(sourceKind)) {
        return targetKind == EndpointKind::VariationFamily
            || targetKind == EndpointKind::CallResponseGroup
            || targetKind == EndpointKind::PatternCollection;
    }
    return false;
}

bool canBeImported(EndpointKind sourceKind) {
    return sourceKind == EndpointKind::Song
        || sourceKind == EndpointKind::CompleteSong
        || sourceKind == EndpointKind::Section
        || sourceKind == EndpointKind::SubsectionSkeleton
        || sourceKind == EndpointKind::InstrumentRole
        || sourceKind == EndpointKind::Clip
        || sourceKind == EndpointKind::CanonicalPattern
        || sourceKind == EndpointKind::PatternInstance
        || sourceKind == EndpointKind::SectionFamily
        || sourceKind == EndpointKind::VariationFamily
        || sourceKind == EndpointKind::CallResponseGroup
        || sourceKind == EndpointKind::PatternCollection
        || sourceKind == EndpointKind::Note;
}

bool canContain(EndpointKind sourceKind, EndpointKind targetKind) {
    switch (sourceKind) {
    case EndpointKind::Song:
        return targetKind == EndpointKind::CompleteSong;
    case EndpointKind::CompleteSong:
        return targetKind == EndpointKind::Section;
    case EndpointKind::Section:
        return targetKind == EndpointKind::SubsectionSkeleton
            || targetKind == EndpointKind::InstrumentRole
            || targetKind == EndpointKind::Clip
            || targetKind == EndpointKind::PatternInstance;
    case EndpointKind::SubsectionSkeleton:
        return targetKind == EndpointKind::InstrumentRole
            || targetKind == EndpointKind::PatternInstance
            || targetKind == EndpointKind::Clip;
    case EndpointKind::InstrumentRole:
        return targetKind == EndpointKind::Clip
            || targetKind == EndpointKind::PatternInstance
            || targetKind == EndpointKind::Note;
    case EndpointKind::Clip:
    case EndpointKind::PatternInstance:
    case EndpointKind::CanonicalPattern:
        return targetKind == EndpointKind::Note;
    case EndpointKind::PatternCollection:
        return targetKind == EndpointKind::CanonicalPattern
            || targetKind == EndpointKind::PatternInstance;
    default:
        return false;
    }
}

std::string readLengthPrefixedField(std::istringstream& stream, const char* fieldName) {
    std::string lengthLine;
    if (!std::getline(stream, lengthLine)) {
        throw std::invalid_argument(std::string("project metadata missing ") + fieldName + " length");
    }

    std::size_t length = 0;
    try {
        length = static_cast<std::size_t>(std::stoull(lengthLine));
    } catch (const std::exception&) {
        throw std::invalid_argument(std::string("project metadata has invalid ") + fieldName + " length");
    }

    std::string value(length, '\0');
    stream.read(value.data(), static_cast<std::streamsize>(length));
    if (stream.gcount() != static_cast<std::streamsize>(length)) {
        throw std::invalid_argument(std::string("project metadata truncated ") + fieldName);
    }
    if (stream.peek() == '\n') {
        stream.get();
    }
    return value;
}

void writeString(std::ostringstream& stream, const std::string& value) {
    stream << value.size() << '\n' << value << '\n';
}

std::string readString(std::istringstream& stream, const char* fieldName) {
    return readLengthPrefixedField(stream, fieldName);
}

void writeSize(std::ostringstream& stream, std::size_t value) {
    stream << value << '\n';
}

std::size_t readSize(std::istringstream& stream, const char* fieldName) {
    std::string line;
    if (!std::getline(stream, line)) {
        throw std::invalid_argument(std::string("project state missing ") + fieldName);
    }
    try {
        return static_cast<std::size_t>(std::stoull(line));
    } catch (const std::exception&) {
        throw std::invalid_argument(std::string("project state has invalid ") + fieldName);
    }
}

void writeInt(std::ostringstream& stream, int value) {
    stream << value << '\n';
}

int readInt(std::istringstream& stream, const char* fieldName) {
    std::string line;
    if (!std::getline(stream, line)) {
        throw std::invalid_argument(std::string("project state missing ") + fieldName);
    }
    try {
        return std::stoi(line);
    } catch (const std::exception&) {
        throw std::invalid_argument(std::string("project state has invalid ") + fieldName);
    }
}

void writeDouble(std::ostringstream& stream, double value) {
    stream << std::setprecision(std::numeric_limits<double>::max_digits10) << value << '\n';
}

double readDouble(std::istringstream& stream, const char* fieldName) {
    std::string line;
    if (!std::getline(stream, line)) {
        throw std::invalid_argument(std::string("project state missing ") + fieldName);
    }
    try {
        return std::stod(line);
    } catch (const std::exception&) {
        throw std::invalid_argument(std::string("project state has invalid ") + fieldName);
    }
}

void writeStringVector(std::ostringstream& stream, const std::vector<std::string>& values) {
    writeSize(stream, values.size());
    for (const auto& value : values) {
        writeString(stream, value);
    }
}

std::vector<std::string> readStringVector(std::istringstream& stream, const char* fieldName) {
    std::vector<std::string> values;
    std::size_t count = readSize(stream, fieldName);
    values.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        values.push_back(readString(stream, fieldName));
    }
    return values;
}

void writeSizeVector(std::ostringstream& stream, const std::vector<std::size_t>& values) {
    writeSize(stream, values.size());
    for (std::size_t value : values) {
        writeSize(stream, value);
    }
}

std::vector<std::size_t> readSizeVector(std::istringstream& stream, const char* fieldName) {
    std::vector<std::size_t> values;
    std::size_t count = readSize(stream, fieldName);
    values.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        values.push_back(readSize(stream, fieldName));
    }
    return values;
}

void appendMidiText(std::vector<std::uint8_t>& data, const char* text) {
    while (*text) {
        data.push_back(static_cast<std::uint8_t>(*text++));
    }
}

void appendMidiU16(std::vector<std::uint8_t>& data, std::uint16_t value) {
    data.push_back(static_cast<std::uint8_t>((value >> 8) & 0xff));
    data.push_back(static_cast<std::uint8_t>(value & 0xff));
}

void appendMidiU32(std::vector<std::uint8_t>& data, std::uint32_t value) {
    data.push_back(static_cast<std::uint8_t>((value >> 24) & 0xff));
    data.push_back(static_cast<std::uint8_t>((value >> 16) & 0xff));
    data.push_back(static_cast<std::uint8_t>((value >> 8) & 0xff));
    data.push_back(static_cast<std::uint8_t>(value & 0xff));
}

void appendMidiVariableLength(std::vector<std::uint8_t>& data, std::uint32_t value) {
    std::uint8_t buffer[4]{};
    int index = 3;
    buffer[index] = static_cast<std::uint8_t>(value & 0x7f);
    while ((value >>= 7) > 0 && index > 0) {
        --index;
        buffer[index] = static_cast<std::uint8_t>((value & 0x7f) | 0x80);
    }
    for (; index < 4; ++index) {
        data.push_back(buffer[index]);
    }
}

void appendMidiMetaText(std::vector<std::uint8_t>& data, std::uint8_t type, const std::string& text) {
    data.push_back(0xff);
    data.push_back(type);
    appendMidiVariableLength(data, static_cast<std::uint32_t>(text.size()));
    data.insert(data.end(), text.begin(), text.end());
}

struct MidiTrackEvent {
    std::uint32_t tick = 0;
    int order = 0;
    int pitch = 0;
    std::vector<std::uint8_t> bytes;
};

std::vector<std::uint8_t> buildMidiTrack(std::vector<MidiTrackEvent> events) {
    std::sort(events.begin(), events.end(), [](const MidiTrackEvent& left, const MidiTrackEvent& right) {
        if (left.tick != right.tick) {
            return left.tick < right.tick;
        }
        if (left.order != right.order) {
            return left.order < right.order;
        }
        return left.pitch < right.pitch;
    });

    std::vector<std::uint8_t> body;
    std::uint32_t previousTick = 0;
    for (const auto& event : events) {
        appendMidiVariableLength(body, event.tick - previousTick);
        body.insert(body.end(), event.bytes.begin(), event.bytes.end());
        previousTick = event.tick;
    }
    appendMidiVariableLength(body, 0);
    body.push_back(0xff);
    body.push_back(0x2f);
    body.push_back(0x00);

    std::vector<std::uint8_t> chunk;
    appendMidiText(chunk, "MTrk");
    appendMidiU32(chunk, static_cast<std::uint32_t>(body.size()));
    chunk.insert(chunk.end(), body.begin(), body.end());
    return chunk;
}

std::uint32_t beatToMidiTick(double beat, int ticksPerQuarter) {
    if (beat <= 0.0) {
        return 0;
    }
    double ticks = std::round(beat * static_cast<double>(ticksPerQuarter));
    if (ticks > static_cast<double>(std::numeric_limits<std::uint32_t>::max())) {
        throw std::invalid_argument("MIDI export note beat is too large");
    }
    return static_cast<std::uint32_t>(ticks);
}

std::vector<std::uint8_t> midiTempoBytes(double bpm) {
    if (!std::isfinite(bpm) || bpm <= 0.0) {
        throw std::invalid_argument("MIDI export tempo BPM must be positive");
    }
    auto microseconds = static_cast<std::uint32_t>(std::round(60000000.0 / bpm));
    microseconds = std::clamp<std::uint32_t>(microseconds, 1, 0x00ffffff);
    return {
        0xff,
        0x51,
        0x03,
        static_cast<std::uint8_t>((microseconds >> 16) & 0xff),
        static_cast<std::uint8_t>((microseconds >> 8) & 0xff),
        static_cast<std::uint8_t>(microseconds & 0xff)
    };
}

std::uint8_t midiDenominatorPower(int denominator) {
    if (denominator <= 0 || (denominator & (denominator - 1)) != 0) {
        throw std::invalid_argument("MIDI export time signature denominator must be a power of two");
    }
    std::uint8_t power = 0;
    while (denominator > 1) {
        denominator /= 2;
        ++power;
    }
    return power;
}

std::string normalizedKeyMode(std::string mode) {
    std::transform(mode.begin(), mode.end(), mode.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return mode;
}

std::optional<std::int8_t> midiKeyFifths(const KeyMapEntry& key) {
    static const std::map<std::string, int> major{
        {"Cb", -7}, {"Gb", -6}, {"Db", -5}, {"Ab", -4}, {"Eb", -3}, {"Bb", -2}, {"F", -1},
        {"C", 0}, {"G", 1}, {"D", 2}, {"A", 3}, {"E", 4}, {"B", 5}, {"F#", 6}, {"C#", 7}
    };
    static const std::map<std::string, int> minor{
        {"Ab", -7}, {"Eb", -6}, {"Bb", -5}, {"F", -4}, {"C", -3}, {"G", -2}, {"D", -1},
        {"A", 0}, {"E", 1}, {"B", 2}, {"F#", 3}, {"C#", 4}, {"G#", 5}, {"D#", 6}, {"A#", 7}
    };

    const auto mode = normalizedKeyMode(key.mode);
    const auto& map = mode == "minor" ? minor : major;
    auto found = map.find(key.root);
    if (found == map.end()) {
        return std::nullopt;
    }
    return static_cast<std::int8_t>(found->second);
}

EndpointKind parseEndpointKind(const std::string& value) {
    if (value == "song") return EndpointKind::Song;
    if (value == "complete_song") return EndpointKind::CompleteSong;
    if (value == "section") return EndpointKind::Section;
    if (value == "subsection_skeleton") return EndpointKind::SubsectionSkeleton;
    if (value == "instrument_role") return EndpointKind::InstrumentRole;
    if (value == "clip") return EndpointKind::Clip;
    if (value == "canonical_pattern") return EndpointKind::CanonicalPattern;
    if (value == "pattern_instance") return EndpointKind::PatternInstance;
    if (value == "section_family") return EndpointKind::SectionFamily;
    if (value == "variation_family") return EndpointKind::VariationFamily;
    if (value == "call_response_group") return EndpointKind::CallResponseGroup;
    if (value == "pattern_collection") return EndpointKind::PatternCollection;
    if (value == "note") return EndpointKind::Note;
    if (value == "proposal") return EndpointKind::Proposal;
    if (value == "catalog_source") return EndpointKind::CatalogSource;
    throw std::invalid_argument("unknown endpoint kind: " + value);
}

EdgeType parseEdgeType(const std::string& value) {
    if (value == "contains") return EdgeType::Contains;
    if (value == "instantiates") return EdgeType::Instantiates;
    if (value == "repetition_of") return EdgeType::RepetitionOf;
    if (value == "variation_of") return EdgeType::VariationOf;
    if (value == "simplification_of") return EdgeType::SimplificationOf;
    if (value == "rhythmic_variation_of") return EdgeType::RhythmicVariationOf;
    if (value == "belongs_to_family") return EdgeType::BelongsToFamily;
    if (value == "derived_from_proposal") return EdgeType::DerivedFromProposal;
    if (value == "imported_from") return EdgeType::ImportedFrom;
    throw std::invalid_argument("unknown edge type: " + value);
}

ProposalStatus parseProposalStatus(const std::string& value) {
    if (value == "pending") return ProposalStatus::Pending;
    if (value == "auditioned") return ProposalStatus::Auditioned;
    if (value == "accepted") return ProposalStatus::Accepted;
    if (value == "rejected") return ProposalStatus::Rejected;
    if (value == "partially_accepted") return ProposalStatus::PartiallyAccepted;
    throw std::invalid_argument("unknown proposal status: " + value);
}

MaterialRole parseMaterialRole(const std::string& value) {
    if (value == "song_root") return MaterialRole::SongRoot;
    if (value == "new_material") return MaterialRole::NewMaterial;
    if (value == "canonical_reuse") return MaterialRole::CanonicalReuse;
    if (value == "repetition") return MaterialRole::Repetition;
    if (value == "variation") return MaterialRole::Variation;
    if (value == "rhythmic_variation") return MaterialRole::RhythmicVariation;
    if (value == "simplification") return MaterialRole::Simplification;
    if (value == "linked_derivation") return MaterialRole::LinkedDerivation;
    throw std::invalid_argument("unknown material role: " + value);
}

const JsonValue& requireObjectField(const JsonValue& object, const std::string& field) {
    if (object.type != JsonValue::Type::Object) {
        throw std::invalid_argument("proposal JSON expected object for field lookup");
    }
    auto found = object.objectValue.find(field);
    if (found == object.objectValue.end()) {
        throw std::invalid_argument("proposal JSON missing required field: " + field);
    }
    return found->second;
}

const JsonValue* optionalObjectField(const JsonValue& object, const std::string& field) {
    if (object.type != JsonValue::Type::Object) {
        return nullptr;
    }
    auto found = object.objectValue.find(field);
    if (found == object.objectValue.end()) {
        return nullptr;
    }
    return &found->second;
}

std::string requireJsonString(const JsonValue& object, const std::string& field) {
    const auto& value = requireObjectField(object, field);
    if (value.type != JsonValue::Type::String || value.stringValue.empty()) {
        throw std::invalid_argument("proposal JSON field must be a non-empty string: " + field);
    }
    return value.stringValue;
}

std::string optionalJsonString(const JsonValue& object, const std::string& field) {
    const auto* value = optionalObjectField(object, field);
    if (!value || value->type == JsonValue::Type::Null) {
        return {};
    }
    if (value->type != JsonValue::Type::String) {
        throw std::invalid_argument("proposal JSON field must be a string: " + field);
    }
    return value->stringValue;
}

double requireJsonNumber(const JsonValue& object, const std::string& field) {
    const auto& value = requireObjectField(object, field);
    if (value.type != JsonValue::Type::Number || !std::isfinite(value.numberValue)) {
        throw std::invalid_argument("proposal JSON field must be a finite number: " + field);
    }
    return value.numberValue;
}

int requireJsonInteger(const JsonValue& object, const std::string& field) {
    double number = requireJsonNumber(object, field);
    double rounded = std::round(number);
    if (!nearlyEqual(number, rounded)) {
        throw std::invalid_argument("proposal JSON field must be an integer: " + field);
    }
    return static_cast<int>(rounded);
}

bool optionalJsonBool(const JsonValue& object, const std::string& field, bool fallback = false) {
    const auto* value = optionalObjectField(object, field);
    if (!value || value->type == JsonValue::Type::Null) {
        return fallback;
    }
    if (value->type != JsonValue::Type::Bool) {
        throw std::invalid_argument("JSON field must be a boolean: " + field);
    }
    return value->boolValue;
}

std::vector<std::string> catalogEvidenceIds(const JsonValue& root) {
    std::vector<std::string> ids;
    const auto* evidence = optionalObjectField(root, "catalogEvidence");
    if (!evidence || evidence->type == JsonValue::Type::Null) {
        return ids;
    }
    if (evidence->type != JsonValue::Type::Array) {
        throw std::invalid_argument("proposal JSON catalogEvidence must be an array");
    }
    for (const auto& item : evidence->arrayValue) {
        if (item.type != JsonValue::Type::Object) {
            throw std::invalid_argument("proposal JSON catalogEvidence item must be an object");
        }
        std::string songId = optionalJsonString(item, "songId");
        if (!songId.empty()) {
            ids.push_back("catalog-song:" + songId);
        }
        std::string sectionId = optionalJsonString(item, "sectionPatternId");
        if (!sectionId.empty()) {
            ids.push_back("catalog-section:" + sectionId);
        }
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

std::vector<ProposalCatalogEvidence> catalogEvidenceSummaries(const JsonValue& root) {
    std::vector<ProposalCatalogEvidence> summaries;
    const auto* evidence = optionalObjectField(root, "catalogEvidence");
    if (!evidence || evidence->type == JsonValue::Type::Null) {
        return summaries;
    }
    if (evidence->type != JsonValue::Type::Array) {
        throw std::invalid_argument("proposal JSON catalogEvidence must be an array");
    }
    summaries.reserve(evidence->arrayValue.size());
    for (const auto& item : evidence->arrayValue) {
        if (item.type != JsonValue::Type::Object) {
            throw std::invalid_argument("proposal JSON catalogEvidence item must be an object");
        }
        summaries.push_back({
            optionalJsonString(item, "songId"),
            optionalJsonString(item, "label"),
            optionalJsonString(item, "sectionPatternId"),
            optionalJsonString(item, "sectionPurpose"),
            optionalJsonString(item, "role"),
            optionalJsonString(item, "reason")
        });
    }
    return summaries;
}

struct CatalogEvidenceContextIndex {
    std::set<std::string> songIds;
    std::set<std::string> sectionPatternIds;
    std::map<std::string, std::set<std::string>> sectionPatternIdsBySong;
    std::set<std::string> sourcePatternIds;
    std::set<double> sourceStartTicks;
    std::map<std::string, std::set<double>> sourceStartTicksByPattern;

    void add(const std::string& songId, const std::string& sectionPatternId = {}) {
        if (songId.empty()) {
            return;
        }
        songIds.insert(songId);
        if (!sectionPatternId.empty()) {
            sectionPatternIds.insert(sectionPatternId);
            sectionPatternIdsBySong[songId].insert(sectionPatternId);
        }
    }

    void addSourcePattern(const std::string& sourcePatternId) {
        if (!sourcePatternId.empty()) {
            sourcePatternIds.insert(sourcePatternId);
        }
    }

    void addSourceTick(const std::string& sourcePatternId, double sourceStartTick) {
        if (!std::isfinite(sourceStartTick) || sourceStartTick < 0.0) {
            return;
        }
        sourceStartTicks.insert(sourceStartTick);
        if (!sourcePatternId.empty()) {
            sourceStartTicksByPattern[sourcePatternId].insert(sourceStartTick);
        }
    }
};

template <typename Fn>
void forEachOptionalObjectArrayField(const JsonValue& object, const std::string& field, Fn&& fn) {
    const auto* value = optionalObjectField(object, field);
    if (!value || value->type == JsonValue::Type::Null) {
        return;
    }
    if (value->type != JsonValue::Type::Array) {
        throw std::invalid_argument("proposal context JSON field must be an array: " + field);
    }
    for (const auto& item : value->arrayValue) {
        if (item.type != JsonValue::Type::Object) {
            throw std::invalid_argument("proposal context JSON array item must be an object: " + field);
        }
        fn(item);
    }
}

void addCatalogEvidenceItemToIndex(CatalogEvidenceContextIndex& index, const JsonValue& item) {
    if (item.type != JsonValue::Type::Object) {
        return;
    }
    const auto songId = optionalJsonString(item, "songId");
    index.add(songId);
    forEachOptionalObjectArrayField(item, "matchingSections", [&](const JsonValue& section) {
        index.add(songId, optionalJsonString(section, "sectionPatternId"));
    });
}

void addCatalogNoteEvidenceItemToIndex(CatalogEvidenceContextIndex& index, const JsonValue& item) {
    if (item.type != JsonValue::Type::Object) {
        return;
    }
    const auto itemPatternId = optionalJsonString(item, "sourcePatternId");
    index.addSourcePattern(itemPatternId);
    forEachOptionalObjectArrayField(item, "notes", [&](const JsonValue& note) {
        auto notePatternId = optionalJsonString(note, "sourcePatternId");
        if (notePatternId.empty()) {
            notePatternId = itemPatternId;
        }
        index.addSourcePattern(notePatternId);
        const auto* sourceStartTick = optionalObjectField(note, "sourceStartTick");
        if (sourceStartTick != nullptr && sourceStartTick->type != JsonValue::Type::Null) {
            if (sourceStartTick->type != JsonValue::Type::Number || !std::isfinite(sourceStartTick->numberValue)
                    || sourceStartTick->numberValue < 0.0) {
                throw std::invalid_argument("proposal context JSON sourceStartTick must be a non-negative number");
            }
            index.addSourceTick(notePatternId, sourceStartTick->numberValue);
        }
    });
}

CatalogEvidenceContextIndex catalogEvidenceContextIndex(const JsonValue& context) {
    CatalogEvidenceContextIndex index;
    const auto* catalog = optionalObjectField(context, "catalog");
    if (catalog == nullptr || catalog->type != JsonValue::Type::Object) {
        return index;
    }

    if (const auto* queryEvidence = optionalObjectField(*catalog, "queryEvidence")) {
        if (queryEvidence->type == JsonValue::Type::Object) {
            forEachOptionalObjectArrayField(*queryEvidence, "results", [&](const JsonValue& item) {
                index.add(optionalJsonString(item, "songId"), optionalJsonString(item, "sectionPatternId"));
            });
        }
    }
    forEachOptionalObjectArrayField(*catalog, "detailEvidence", [&](const JsonValue& item) {
        addCatalogEvidenceItemToIndex(index, item);
    });
    forEachOptionalObjectArrayField(*catalog, "relevanceHints", [&](const JsonValue& item) {
        addCatalogEvidenceItemToIndex(index, item);
    });
    forEachOptionalObjectArrayField(*catalog, "noteEvidence", [&](const JsonValue& item) {
        addCatalogNoteEvidenceItemToIndex(index, item);
    });
    return index;
}

std::optional<std::string> provenanceValue(const NoteEvent& note, const std::string& prefix) {
    for (const auto& provenance : note.provenanceIds) {
        if (provenance.rfind(prefix, 0) == 0) {
            return provenance.substr(prefix.size());
        }
    }
    return std::nullopt;
}

std::optional<double> parseNonNegativeProvenanceNumber(const std::string& value) {
    try {
        std::size_t parsed = 0;
        const double number = std::stod(value, &parsed);
        if (parsed == value.size() && std::isfinite(number) && number >= 0.0) {
            return number;
        }
    } catch (const std::exception&) {
    }
    return std::nullopt;
}

bool containsNumber(const std::set<double>& values, double target) {
    return std::any_of(values.begin(), values.end(), [&](double value) {
        return nearlyEqual(value, target);
    });
}

void appendUnique(std::vector<std::string>& values, const std::string& value) {
    if (!value.empty() && std::find(values.begin(), values.end(), value) == values.end()) {
        values.push_back(value);
    }
}

void appendPrefixedOptional(std::vector<std::string>& values, const std::string& prefix, const std::string& value) {
    if (!value.empty()) {
        appendUnique(values, prefix + value);
    }
}

std::string optionalProposalSourceString(const JsonValue& object, const std::string& field) {
    const auto* value = optionalObjectField(object, field);
    if (!value || value->type == JsonValue::Type::Null) {
        return {};
    }
    if (value->type != JsonValue::Type::String) {
        throw std::invalid_argument("proposal JSON source field must be a string: " + field);
    }
    if (value->stringValue.empty()) {
        throw std::invalid_argument("proposal JSON source field must be non-empty when present: " + field);
    }
    return value->stringValue;
}

std::string optionalJsonNonNegativeNumberToken(const JsonValue& object, const std::string& field) {
    const auto* value = optionalObjectField(object, field);
    if (!value || value->type == JsonValue::Type::Null) {
        return {};
    }
    if (value->type != JsonValue::Type::Number || !std::isfinite(value->numberValue)) {
        throw std::invalid_argument("proposal JSON field must be a finite number: " + field);
    }
    if (value->numberValue < 0.0) {
        throw std::invalid_argument("proposal JSON field must be non-negative: " + field);
    }
    std::ostringstream stream;
    stream << std::setprecision(std::numeric_limits<double>::max_digits10) << value->numberValue;
    return stream.str();
}

void appendProposalNoteSourceProvenance(std::vector<std::string>& provenanceIds, const JsonValue& note) {
    appendPrefixedOptional(provenanceIds, "source-graph-clip:", optionalProposalSourceString(note, "sourceGraphClipId"));
    appendPrefixedOptional(provenanceIds, "source-graph-note:", optionalProposalSourceString(note, "sourceGraphNoteId"));
    appendPrefixedOptional(provenanceIds, "source-catalog-pattern:", optionalProposalSourceString(note, "sourceCatalogPatternId"));
    std::string sourceStartTick = optionalJsonNonNegativeNumberToken(note, "sourceCatalogStartTick");
    if (!sourceStartTick.empty()) {
        appendUnique(provenanceIds, "source-catalog-start-tick:" + sourceStartTick);
    }
}

int optionalJsonIntegerDefault(const JsonValue& object, const std::string& field, int fallback = 0) {
    const auto* value = optionalObjectField(object, field);
    if (!value || value->type == JsonValue::Type::Null) {
        return fallback;
    }
    if (value->type != JsonValue::Type::Number || !std::isfinite(value->numberValue)) {
        throw std::invalid_argument("catalog JSON field must be a finite number: " + field);
    }
    double rounded = std::round(value->numberValue);
    if (!nearlyEqual(value->numberValue, rounded)) {
        throw std::invalid_argument("catalog JSON field must be an integer: " + field);
    }
    return static_cast<int>(rounded);
}

int optionalJsonIntegerAny(const JsonValue& object, const std::vector<std::string>& fields, int fallback = 0) {
    for (const auto& field : fields) {
        if (optionalObjectField(object, field)) {
            return optionalJsonIntegerDefault(object, field, fallback);
        }
    }
    return fallback;
}

std::vector<std::string> optionalJsonStringArray(const JsonValue& object, const std::string& field) {
    std::vector<std::string> values;
    const auto* value = optionalObjectField(object, field);
    if (!value || value->type == JsonValue::Type::Null) {
        return values;
    }
    if (value->type != JsonValue::Type::Array) {
        throw std::invalid_argument("catalog JSON field must be an array: " + field);
    }
    values.reserve(value->arrayValue.size());
    for (const auto& item : value->arrayValue) {
        if (item.type != JsonValue::Type::String) {
            throw std::invalid_argument("catalog JSON string array item must be a string: " + field);
        }
        values.push_back(item.stringValue);
    }
    return values;
}

std::vector<std::size_t> optionalJsonSizeArray(const JsonValue& object, const std::string& field) {
    std::vector<std::size_t> values;
    const auto* value = optionalObjectField(object, field);
    if (!value || value->type == JsonValue::Type::Null) {
        return values;
    }
    if (value->type != JsonValue::Type::Array) {
        throw std::invalid_argument("catalog JSON field must be an array: " + field);
    }
    values.reserve(value->arrayValue.size());
    for (const auto& item : value->arrayValue) {
        if (item.type != JsonValue::Type::Number || !std::isfinite(item.numberValue) || item.numberValue < 0.0) {
            throw std::invalid_argument("catalog JSON size array item must be a non-negative number: " + field);
        }
        values.push_back(static_cast<std::size_t>(std::round(item.numberValue)));
    }
    return values;
}

std::vector<int> optionalJsonIntArray(const JsonValue& object, const std::string& field) {
    std::vector<int> values;
    const auto* value = optionalObjectField(object, field);
    if (!value || value->type == JsonValue::Type::Null) {
        return values;
    }
    if (value->type != JsonValue::Type::Array) {
        throw std::invalid_argument("catalog JSON field must be an array: " + field);
    }
    values.reserve(value->arrayValue.size());
    for (const auto& item : value->arrayValue) {
        if (item.type != JsonValue::Type::Number || !std::isfinite(item.numberValue)) {
            throw std::invalid_argument("catalog JSON integer array item must be a finite number: " + field);
        }
        double rounded = std::round(item.numberValue);
        if (!nearlyEqual(item.numberValue, rounded)) {
            throw std::invalid_argument("catalog JSON integer array item must be an integer: " + field);
        }
        values.push_back(static_cast<int>(rounded));
    }
    return values;
}

std::map<std::string, int> optionalJsonStringIntMap(const JsonValue& object, const std::string& field) {
    std::map<std::string, int> values;
    const auto* value = optionalObjectField(object, field);
    if (!value || value->type == JsonValue::Type::Null) {
        return values;
    }
    if (value->type != JsonValue::Type::Object) {
        throw std::invalid_argument("catalog JSON field must be an object: " + field);
    }
    for (const auto& item : value->objectValue) {
        if (item.second.type != JsonValue::Type::Number || !std::isfinite(item.second.numberValue)) {
            throw std::invalid_argument("catalog JSON object count must be a finite number: " + field);
        }
        double rounded = std::round(item.second.numberValue);
        if (!nearlyEqual(item.second.numberValue, rounded)) {
            throw std::invalid_argument("catalog JSON object count must be an integer: " + field);
        }
        values[item.first] = static_cast<int>(rounded);
    }
    return values;
}

template <typename Fn>
void forEachJsonArray(const JsonValue& object, const std::string& field, Fn&& fn) {
    const auto* value = optionalObjectField(object, field);
    if (!value || value->type == JsonValue::Type::Null) {
        return;
    }
    if (value->type != JsonValue::Type::Array) {
        throw std::invalid_argument("project JSON field must be an array: " + field);
    }
    for (const auto& item : value->arrayValue) {
        if (item.type != JsonValue::Type::Object) {
            throw std::invalid_argument("project JSON array item must be an object: " + field);
        }
        fn(item);
    }
}

LoopRange projectLoopRange(const JsonValue& object) {
    const auto& loop = requireObjectField(object, "loop");
    if (loop.type != JsonValue::Type::Object) {
        throw std::invalid_argument("project JSON loop must be an object");
    }
    return {requireJsonNumber(loop, "startBeat"), requireJsonNumber(loop, "endBeat")};
}

std::vector<SectionAssetRequirement> projectSectionAssetRequirements(const JsonValue& manifest) {
    std::vector<SectionAssetRequirement> roleAssets;
    forEachJsonArray(manifest, "roleAssets", [&](const JsonValue& item) {
        roleAssets.push_back({
            requireJsonString(item, "trackId"),
            optionalJsonString(item, "role"),
            optionalJsonString(item, "label"),
            optionalJsonBool(item, "required", true)
        });
    });
    return roleAssets;
}

void validateProposalNote(const NoteEvent& note);

void ensureDefaultTiming(ProjectState& project) {
    if (project.tempoMap.empty()) {
        project.tempoMap.push_back({0.0, 120.0});
    }
    if (project.timeSignatureMap.empty()) {
        project.timeSignatureMap.push_back({0.0, 4, 4});
    }
    if (project.keyMap.empty()) {
        project.keyMap.push_back({0.0, "C", "major"});
    }
}

NoteEvent projectNoteEvent(const JsonValue& item) {
    NoteEvent note;
    note.id = requireJsonString(item, "id");
    note.pitch = requireJsonInteger(item, "pitch");
    note.velocity = requireJsonInteger(item, "velocity");
    note.startBeat = requireJsonNumber(item, "startBeat");
    note.durationBeats = requireJsonNumber(item, "durationBeats");
    note.source = optionalJsonString(item, "source");
    note.provenanceIds = optionalJsonStringArray(item, "provenanceIds");
    note.rawPerformanceEventIds = optionalJsonStringArray(item, "rawPerformanceEventIds");
    validateProposalNote(note);
    return note;
}

std::vector<NoteEvent> projectNoteEvents(const JsonValue& object) {
    std::vector<NoteEvent> notes;
    const auto* value = optionalObjectField(object, "notes");
    if (!value || value->type == JsonValue::Type::Null) {
        return notes;
    }
    if (value->type != JsonValue::Type::Array) {
        throw std::invalid_argument("project JSON notes must be an array");
    }
    notes.reserve(value->arrayValue.size());
    for (const auto& item : value->arrayValue) {
        if (item.type != JsonValue::Type::Object) {
            throw std::invalid_argument("project JSON note must be an object");
        }
        notes.push_back(projectNoteEvent(item));
    }
    return notes;
}

std::optional<std::size_t> optionalJsonSize(const JsonValue& object, const std::string& field) {
    const auto* value = optionalObjectField(object, field);
    if (!value || value->type == JsonValue::Type::Null) {
        return std::nullopt;
    }
    if (value->type != JsonValue::Type::Number || !std::isfinite(value->numberValue) || value->numberValue < 0.0) {
        throw std::invalid_argument("project JSON field must be a non-negative integer: " + field);
    }
    double rounded = std::round(value->numberValue);
    if (!nearlyEqual(value->numberValue, rounded)) {
        throw std::invalid_argument("project JSON field must be an integer: " + field);
    }
    return static_cast<std::size_t>(rounded);
}

RelationshipEdge projectRelationshipEdge(const JsonValue& item) {
    RelationshipEdge edge;
    edge.id = requireJsonString(item, "id");
    edge.type = parseEdgeType(requireJsonString(item, "type"));
    edge.sourceKind = parseEndpointKind(requireJsonString(item, "sourceKind"));
    edge.sourceId = requireJsonString(item, "sourceId");
    edge.targetKind = parseEndpointKind(requireJsonString(item, "targetKind"));
    edge.targetId = requireJsonString(item, "targetId");
    edge.orderIndex = optionalJsonSize(item, "orderIndex");
    edge.orderPath = optionalJsonSizeArray(item, "orderPath");
    edge.evidence = optionalJsonString(item, "evidence");
    return edge;
}

std::vector<CatalogFacetCount> catalogFacetCounts(const JsonValue* value) {
    std::vector<CatalogFacetCount> counts;
    if (!value || value->type == JsonValue::Type::Null) {
        return counts;
    }
    if (value->type != JsonValue::Type::Object) {
        throw std::invalid_argument("catalog JSON facet must be an object");
    }
    counts.reserve(value->objectValue.size());
    for (const auto& item : value->objectValue) {
        if (item.second.type != JsonValue::Type::Number || !std::isfinite(item.second.numberValue)) {
            throw std::invalid_argument("catalog JSON facet count must be a finite number");
        }
        counts.push_back({item.first, static_cast<int>(std::round(item.second.numberValue))});
    }
    std::sort(counts.begin(), counts.end(), [](const CatalogFacetCount& a, const CatalogFacetCount& b) {
        if (a.count != b.count) {
            return a.count > b.count;
        }
        return a.name < b.name;
    });
    return counts;
}

std::vector<CatalogSectionPreview> catalogSectionPreviews(const JsonValue& song) {
    std::vector<CatalogSectionPreview> sections;
    const auto* sectionPlans = optionalObjectField(song, "sectionPlans");
    if (!sectionPlans || sectionPlans->type == JsonValue::Type::Null) {
        return sections;
    }
    if (sectionPlans->type != JsonValue::Type::Array) {
        throw std::invalid_argument("catalog JSON sectionPlans must be an array");
    }
    sections.reserve(sectionPlans->arrayValue.size());
    for (const auto& item : sectionPlans->arrayValue) {
        if (item.type != JsonValue::Type::Object) {
            throw std::invalid_argument("catalog JSON section plan must be an object");
        }
        CatalogSectionPreview section;
        section.id = optionalJsonString(item, "id");
        section.name = optionalJsonString(item, "name");
        section.sectionPurpose = optionalJsonString(item, "sectionPurpose");
        section.loopPolicy = optionalJsonString(item, "loopPolicy");
        section.sectionFamilyId = optionalJsonString(item, "sectionFamilyId");
        section.sectionFamilyMode = optionalJsonString(item, "sectionFamilyMode");
        section.sectionSkeletonId = optionalJsonString(item, "sectionSkeletonId");
        if (const auto* manifest = optionalObjectField(item, "assetManifest")) {
            if (manifest->type != JsonValue::Type::Object) {
                throw std::invalid_argument("catalog JSON section assetManifest must be an object");
            }
            section.roleAssetLabels = optionalJsonStringArray(*manifest, "assetNormalizedLabels");
            if (section.roleAssetLabels.empty()) {
                section.roleAssetLabels = optionalJsonStringArray(*manifest, "assetLabels");
            }
        }
        sections.push_back(std::move(section));
    }
    return sections;
}

std::vector<CatalogPatternPreview> catalogPatternPreviews(const JsonValue& song) {
    std::vector<CatalogPatternPreview> patterns;
    const auto* patternDetails = optionalObjectField(song, "patternDetails");
    if (!patternDetails || patternDetails->type == JsonValue::Type::Null) {
        return patterns;
    }
    if (patternDetails->type != JsonValue::Type::Array) {
        throw std::invalid_argument("catalog JSON patternDetails must be an array");
    }
    patterns.reserve(patternDetails->arrayValue.size());
    for (const auto& item : patternDetails->arrayValue) {
        if (item.type != JsonValue::Type::Object) {
            throw std::invalid_argument("catalog JSON pattern detail must be an object");
        }
        CatalogPatternPreview pattern;
        pattern.id = optionalJsonString(item, "id");
        pattern.name = optionalJsonString(item, "name");
        pattern.primitiveType = optionalJsonString(item, "primitiveType");
        pattern.containerKind = optionalJsonString(item, "containerKind");
        pattern.sectionPurpose = optionalJsonString(item, "sectionPurpose");
        pattern.subsectionFunction = optionalJsonString(item, "subsectionFunction");
        pattern.loopPolicy = optionalJsonString(item, "loopPolicy");
        pattern.orderedChildPatternIds = optionalJsonStringArray(item, "orderedChildPatternIds");
        if (const auto* harmonic = optionalObjectField(item, "harmonicFingerprint")) {
            if (harmonic->type != JsonValue::Type::Object) {
                throw std::invalid_argument("catalog JSON harmonicFingerprint must be an object");
            }
            pattern.harmonicNoteCount = optionalJsonIntegerDefault(*harmonic, "noteCount");
            pattern.bassPitchClass = optionalJsonIntegerDefault(*harmonic, "bassPitchClass", -1);
            pattern.strongestPitchClass = optionalJsonIntegerDefault(*harmonic, "strongestPitchClass", -1);
        }
        if (const auto* rhythmic = optionalObjectField(item, "rhythmicFingerprint")) {
            if (rhythmic->type != JsonValue::Type::Object) {
                throw std::invalid_argument("catalog JSON rhythmicFingerprint must be an object");
            }
            pattern.rhythmicFingerprint.present = true;
            pattern.rhythmicFingerprint.noteCount = optionalJsonIntegerDefault(*rhythmic, "noteCount");
            pattern.rhythmicFingerprint.spanTicks = optionalJsonIntegerDefault(*rhythmic, "spanTicks");
            pattern.rhythmicFingerprint.totalDurationTicks = optionalJsonIntegerDefault(*rhythmic, "totalDurationTicks");
            pattern.rhythmicFingerprint.smallestGridTicks = optionalJsonIntegerDefault(*rhythmic, "smallestGridTicks");
            pattern.rhythmicFingerprint.uniqueDurationTicks = optionalJsonIntArray(*rhythmic, "uniqueDurationTicks");
            pattern.rhythmicFingerprint.durationTickCounts = optionalJsonStringIntMap(*rhythmic, "durationTickCounts");
            pattern.rhythmicFingerprint.onsetIntervalTicks = optionalJsonIntArray(*rhythmic, "onsetIntervalTicks");
        }
        if (!pattern.id.empty() || !pattern.name.empty()) {
            patterns.push_back(std::move(pattern));
        }
    }
    return patterns;
}

std::vector<CatalogPatternInstancePreview> catalogPatternInstancePreviews(const JsonValue& song) {
    std::vector<CatalogPatternInstancePreview> instances;
    const auto* patternInstanceDetails = optionalObjectField(song, "patternInstanceDetails");
    if (!patternInstanceDetails || patternInstanceDetails->type == JsonValue::Type::Null) {
        return instances;
    }
    if (patternInstanceDetails->type != JsonValue::Type::Array) {
        throw std::invalid_argument("catalog JSON patternInstanceDetails must be an array");
    }
    instances.reserve(patternInstanceDetails->arrayValue.size());
    for (const auto& item : patternInstanceDetails->arrayValue) {
        if (item.type != JsonValue::Type::Object) {
            throw std::invalid_argument("catalog JSON pattern instance detail must be an object");
        }
        CatalogPatternInstancePreview instance;
        instance.id = optionalJsonString(item, "id");
        instance.sourcePatternId = optionalJsonString(item, "sourcePatternId");
        instance.canonicalPatternId = optionalJsonString(item, "canonicalPatternId");
        instance.materialRole = optionalJsonString(item, "materialRole");
        instance.primitiveType = optionalJsonString(item, "primitiveType");
        instance.orderPath = optionalJsonSizeArray(item, "orderPath");
        if (!instance.id.empty()) {
            instances.push_back(std::move(instance));
        }
    }
    return instances;
}

std::vector<CatalogRelationshipPreview> catalogRelationshipPreviews(const JsonValue& song) {
    std::vector<CatalogRelationshipPreview> edges;
    const auto* relationshipEdges = optionalObjectField(song, "relationshipEdges");
    if (!relationshipEdges || relationshipEdges->type == JsonValue::Type::Null) {
        return edges;
    }
    if (relationshipEdges->type != JsonValue::Type::Array) {
        throw std::invalid_argument("catalog JSON relationshipEdges must be an array");
    }
    edges.reserve(relationshipEdges->arrayValue.size());
    for (const auto& item : relationshipEdges->arrayValue) {
        if (item.type != JsonValue::Type::Object) {
            throw std::invalid_argument("catalog JSON relationship edge must be an object");
        }
        CatalogRelationshipPreview edge;
        edge.edgeType = optionalJsonString(item, "edgeType");
        edge.oldType = optionalJsonString(item, "oldType");
        edge.sourceId = optionalJsonString(item, "sourceId");
        edge.targetId = optionalJsonString(item, "targetId");
        edge.scope = optionalJsonString(item, "scope");
        edge.label = optionalJsonString(item, "label");
        if (!edge.edgeType.empty() || !edge.oldType.empty()) {
            edges.push_back(std::move(edge));
        }
    }
    return edges;
}

std::vector<CatalogSourceSettingsPreview> catalogSourceSettingsPreviews(const JsonValue& song) {
    std::vector<CatalogSourceSettingsPreview> refs;
    const auto* sourceSettingsRefs = optionalObjectField(song, "sourceSettingsRefs");
    if (!sourceSettingsRefs || sourceSettingsRefs->type == JsonValue::Type::Null) {
        return refs;
    }
    if (sourceSettingsRefs->type != JsonValue::Type::Array) {
        throw std::invalid_argument("catalog JSON sourceSettingsRefs must be an array");
    }
    refs.reserve(sourceSettingsRefs->arrayValue.size());
    for (const auto& item : sourceSettingsRefs->arrayValue) {
        if (item.type != JsonValue::Type::Object) {
            throw std::invalid_argument("catalog JSON source settings ref must be an object");
        }
        CatalogSourceSettingsPreview ref;
        ref.settingsPath = optionalJsonString(item, "settingsPath");
        if (const auto* exists = optionalObjectField(item, "exists")) {
            if (exists->type != JsonValue::Type::Bool) {
                throw std::invalid_argument("catalog JSON source settings exists must be a boolean");
            }
            ref.exists = exists->boolValue;
        }
        ref.title = optionalJsonString(item, "title");
        ref.scale = optionalJsonString(item, "scale");
        ref.copyMode = optionalJsonString(item, "copyMode");
        ref.snapMode = optionalJsonString(item, "snapMode");
        ref.patternCount = optionalJsonIntegerDefault(item, "patternCount");
        if (!ref.settingsPath.empty()) {
            refs.push_back(std::move(ref));
        }
    }
    return refs;
}

std::vector<CatalogSongPreview> catalogSongPreviews(const JsonValue* value) {
    std::vector<CatalogSongPreview> songs;
    if (!value || value->type == JsonValue::Type::Null) {
        return songs;
    }
    if (value->type != JsonValue::Type::Array) {
        throw std::invalid_argument("catalog JSON songs/items must be an array");
    }
    songs.reserve(value->arrayValue.size());
    for (const auto& item : value->arrayValue) {
        if (item.type != JsonValue::Type::Object) {
            throw std::invalid_argument("catalog JSON song item must be an object");
        }
        CatalogSongPreview song;
        song.songId = optionalJsonString(item, "songId");
        song.label = optionalJsonString(item, "label");
        song.sections = optionalJsonIntegerDefault(item, "sections");
        song.patterns = optionalJsonIntegerAny(item, {"patterns", "patternCount"});
        song.patternInstances = optionalJsonIntegerAny(item, {"patternInstances", "patternInstanceCount"});
        song.relationships = optionalJsonIntegerAny(item, {"relationships", "relationshipCount"});
        song.collections = optionalJsonIntegerAny(item, {"collections", "collectionCount"});
        song.sectionPlans = catalogSectionPreviews(item);
        song.patternDetails = catalogPatternPreviews(item);
        song.patternInstanceDetails = catalogPatternInstancePreviews(item);
        song.relationshipEdges = catalogRelationshipPreviews(item);
        song.sourceSettingsRefs = catalogSourceSettingsPreviews(item);
        if (!song.songId.empty() || !song.label.empty()) {
            songs.push_back(std::move(song));
        }
    }
    return songs;
}

std::vector<InstrumentCatalogItem> instrumentCatalogItems(const JsonValue* value) {
    std::vector<InstrumentCatalogItem> instruments;
    if (!value || value->type == JsonValue::Type::Null) {
        return instruments;
    }
    if (value->type != JsonValue::Type::Array) {
        throw std::invalid_argument("instrument catalog instruments must be an array");
    }
    instruments.reserve(value->arrayValue.size());
    for (const auto& item : value->arrayValue) {
        if (item.type != JsonValue::Type::Object) {
            throw std::invalid_argument("instrument catalog item must be an object");
        }
        InstrumentCatalogItem instrument;
        instrument.id = requireJsonString(item, "id");
        instrument.kind = requireJsonString(item, "kind");
        instrument.name = requireJsonString(item, "name");
        instrument.pluginFormat = requireJsonString(item, "pluginFormat");
        instrument.path = optionalJsonString(item, "path");
        const auto* available = optionalObjectField(item, "available");
        if (!available || available->type != JsonValue::Type::Bool) {
            throw std::invalid_argument("instrument catalog available must be a boolean");
        }
        instrument.available = available->boolValue;
        instrument.sf2PresetCount = optionalJsonIntegerDefault(item, "sf2PresetCount");
        const auto* presets = optionalObjectField(item, "sf2Presets");
        if (presets) {
            if (presets->type != JsonValue::Type::Array) {
                throw std::invalid_argument("instrument catalog sf2Presets must be an array");
            }
            for (const auto& presetItem : presets->arrayValue) {
                if (presetItem.type != JsonValue::Type::Object) {
                    throw std::invalid_argument("instrument catalog sf2 preset must be an object");
                }
                SoundFontPreset preset;
                preset.name = requireJsonString(presetItem, "name");
                preset.bank = requireJsonInteger(presetItem, "bank");
                preset.preset = requireJsonInteger(presetItem, "preset");
                if (preset.name.empty()) {
                    throw std::invalid_argument("instrument catalog sf2 preset name is required");
                }
                if (preset.bank < 0 || preset.preset < 0) {
                    throw std::invalid_argument("instrument catalog sf2 preset bank and preset must be non-negative");
                }
                instrument.sf2Presets.push_back(std::move(preset));
            }
        }
        instrument.warnings = optionalJsonStringArray(item, "warnings");
        if (instrument.kind != "builtin" && instrument.kind != "vst3" && instrument.kind != "sf2") {
            throw std::invalid_argument("instrument catalog kind must be builtin, vst3, or sf2");
        }
        if (instrument.kind != "builtin" && instrument.path.empty()) {
            throw std::invalid_argument("instrument catalog external instruments require path");
        }
        if (instrument.kind != "sf2" && (instrument.sf2PresetCount != 0 || !instrument.sf2Presets.empty())) {
            throw std::invalid_argument("instrument catalog sf2 preset metadata is only valid for sf2 instruments");
        }
        if (instrument.sf2PresetCount < 0) {
            throw std::invalid_argument("instrument catalog sf2 preset count must be non-negative");
        }
        if (!instrument.sf2Presets.empty() && instrument.sf2PresetCount != static_cast<int>(instrument.sf2Presets.size())) {
            throw std::invalid_argument("instrument catalog sf2 preset count does not match presets");
        }
        instruments.push_back(std::move(instrument));
    }
    return instruments;
}

void validateProposalNote(const NoteEvent& note) {
    if (note.pitch < 0 || note.pitch > 127) {
        throw std::invalid_argument("proposal note pitch must be 0..127");
    }
    if (note.velocity < 1 || note.velocity > 127) {
        throw std::invalid_argument("proposal note velocity must be 1..127");
    }
    if (!std::isfinite(note.startBeat)) {
        throw std::invalid_argument("proposal note startBeat must be finite");
    }
    if (!std::isfinite(note.durationBeats) || note.durationBeats <= 0.0) {
        throw std::invalid_argument("proposal note durationBeats must be positive");
    }
}

void writeJsonString(std::ostringstream& stream, const std::string& value) {
    stream << '"';
    for (char c : value) {
        switch (c) {
        case '"': stream << "\\\""; break;
        case '\\': stream << "\\\\"; break;
        case '\b': stream << "\\b"; break;
        case '\f': stream << "\\f"; break;
        case '\n': stream << "\\n"; break;
        case '\r': stream << "\\r"; break;
        case '\t': stream << "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                stream << "\\u00" << std::hex << std::setw(2) << std::setfill('0')
                       << static_cast<int>(static_cast<unsigned char>(c)) << std::dec << std::setfill(' ');
            } else {
                stream << c;
            }
            break;
        }
    }
    stream << '"';
}

void writeJsonStringField(std::ostringstream& stream, const char* name, const std::string& value) {
    writeJsonString(stream, name);
    stream << ':';
    writeJsonString(stream, value);
}

void writeJsonNumberField(std::ostringstream& stream, const char* name, double value) {
    writeJsonString(stream, name);
    stream << ':' << std::setprecision(std::numeric_limits<double>::max_digits10) << value;
}

void writeJsonBoolField(std::ostringstream& stream, const char* name, bool value) {
    writeJsonString(stream, name);
    stream << ':' << (value ? "true" : "false");
}

void writeJsonStringArray(std::ostringstream& stream, const std::vector<std::string>& values) {
    stream << '[';
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i) {
            stream << ',';
        }
        writeJsonString(stream, values[i]);
    }
    stream << ']';
}

void writeJsonSizeArray(std::ostringstream& stream, const std::vector<std::size_t>& values) {
    stream << '[';
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i) {
            stream << ',';
        }
        stream << values[i];
    }
    stream << ']';
}

void writeJsonIntArray(std::ostringstream& stream, const std::vector<int>& values) {
    stream << '[';
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i) {
            stream << ',';
        }
        stream << values[i];
    }
    stream << ']';
}

void writeJsonStringArrayField(std::ostringstream& stream, const char* name, const std::vector<std::string>& values) {
    writeJsonString(stream, name);
    stream << ':';
    writeJsonStringArray(stream, values);
}

void writeJsonSizeArrayField(std::ostringstream& stream, const char* name, const std::vector<std::size_t>& values) {
    writeJsonString(stream, name);
    stream << ':';
    writeJsonSizeArray(stream, values);
}

void writeJsonFacetCounts(std::ostringstream& stream, const std::vector<CatalogFacetCount>& values) {
    stream << '{';
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i) {
            stream << ',';
        }
        writeJsonString(stream, values[i].name);
        stream << ':' << values[i].count;
    }
    stream << '}';
}

void writeJsonStringIntMap(std::ostringstream& stream, const std::map<std::string, int>& values) {
    stream << '{';
    bool first = true;
    for (const auto& item : values) {
        if (!first) {
            stream << ',';
        }
        first = false;
        writeJsonString(stream, item.first);
        stream << ':' << item.second;
    }
    stream << '}';
}

const Section* findSection(const ProjectState& project, const std::string& sectionId);
const InstrumentRoleTrack* findTrack(const ProjectState& project, const std::string& trackId);

std::vector<const RelationshipEdge*> containsChildren(const ProjectState& project, EndpointKind sourceKind, const std::string& sourceId) {
    std::vector<const RelationshipEdge*> children;
    for (const auto& edge : project.relationships) {
        if (edge.type == EdgeType::Contains && edge.sourceKind == sourceKind && edge.sourceId == sourceId) {
            children.push_back(&edge);
        }
    }
    std::sort(children.begin(), children.end(), [](const RelationshipEdge* left, const RelationshipEdge* right) {
        if (left->orderPath != right->orderPath) {
            return left->orderPath < right->orderPath;
        }
        if (left->orderIndex != right->orderIndex) {
            return left->orderIndex.value_or(0) < right->orderIndex.value_or(0);
        }
        return left->targetId < right->targetId;
    });
    return children;
}

const Clip* findClipById(const ProjectState& project, const std::string& clipId) {
    auto clip = std::find_if(project.clips.begin(), project.clips.end(), [&](const Clip& candidate) {
        return candidate.id == clipId;
    });
    if (clip == project.clips.end()) {
        return nullptr;
    }
    return &*clip;
}

const SubsectionSkeleton* findSubsectionSkeleton(const ProjectState& project, const std::string& skeletonId) {
    auto skeleton = std::find_if(project.subsectionSkeletons.begin(), project.subsectionSkeletons.end(), [&](const SubsectionSkeleton& candidate) {
        return candidate.id == skeletonId;
    });
    if (skeleton == project.subsectionSkeletons.end()) {
        return nullptr;
    }
    return &*skeleton;
}

const PatternInstance* findPatternInstance(const ProjectState& project, const std::string& instanceId) {
    auto instance = std::find_if(project.patternInstances.begin(), project.patternInstances.end(), [&](const PatternInstance& candidate) {
        return candidate.id == instanceId;
    });
    if (instance == project.patternInstances.end()) {
        return nullptr;
    }
    return &*instance;
}

const CanonicalPattern* findCanonicalPattern(const ProjectState& project, const std::string& patternId) {
    auto pattern = std::find_if(project.canonicalPatterns.begin(), project.canonicalPatterns.end(), [&](const CanonicalPattern& candidate) {
        return candidate.id == patternId;
    });
    if (pattern == project.canonicalPatterns.end()) {
        return nullptr;
    }
    return &*pattern;
}

int committedNoteCount(const ProjectState& project) {
    int count = 0;
    for (const auto& clip : project.clips) {
        count += static_cast<int>(clip.notes.size());
    }
    return count;
}

void writeJsonStringCountMap(std::ostringstream& stream, const std::map<std::string, int>& counts) {
    stream << '{';
    bool first = true;
    for (const auto& [key, count] : counts) {
        if (key.empty()) {
            continue;
        }
        if (!first) {
            stream << ',';
        }
        writeJsonString(stream, key);
        stream << ':' << count;
        first = false;
    }
    stream << '}';
}

void incrementCount(std::map<std::string, int>& counts, const std::string& key) {
    if (!key.empty()) {
        ++counts[key];
    }
}

void writeEndpointSummaryFields(std::ostringstream& stream, const ProjectState& project, EndpointKind kind, const std::string& id) {
    if (kind == EndpointKind::Section) {
        if (const auto* section = findSection(project, id)) {
            stream << ',';
            writeJsonStringField(stream, "name", section->name);
            stream << ',';
            writeJsonStringField(stream, "purpose", section->purpose);
            stream << ',';
            writeJsonStringField(stream, "loopPolicy", section->loopPolicy);
        }
    } else if (kind == EndpointKind::SubsectionSkeleton) {
        if (const auto* skeleton = findSubsectionSkeleton(project, id)) {
            stream << ',';
            writeJsonStringField(stream, "sectionId", skeleton->sectionId);
            stream << ',';
            writeJsonStringField(stream, "function", skeleton->function);
        }
    } else if (kind == EndpointKind::InstrumentRole) {
        if (const auto* track = findTrack(project, id)) {
            stream << ',';
            writeJsonStringField(stream, "sectionId", track->sectionId);
            stream << ',';
            writeJsonStringField(stream, "role", track->role);
        }
    } else if (kind == EndpointKind::Clip) {
        if (const auto* clip = findClipById(project, id)) {
            stream << ',';
            writeJsonStringField(stream, "sectionId", clip->sectionId);
            stream << ',';
            writeJsonStringField(stream, "trackId", clip->trackId);
            stream << ',';
            writeJsonNumberField(stream, "noteCount", static_cast<double>(clip->notes.size()));
        }
    } else if (kind == EndpointKind::PatternInstance) {
        if (const auto* instance = findPatternInstance(project, id)) {
            stream << ',';
            writeJsonStringField(stream, "canonicalPatternId", instance->canonicalPatternId);
            stream << ',';
            writeJsonStringField(stream, "materialRole", toString(instance->materialRole));
        }
    } else if (kind == EndpointKind::CanonicalPattern) {
        if (const auto* pattern = findCanonicalPattern(project, id)) {
            stream << ',';
            writeJsonStringField(stream, "name", pattern->name);
            stream << ',';
            writeJsonStringField(stream, "instrumentRole", pattern->instrumentRole);
        }
    }
}

void writeContainsChildSummary(std::ostringstream& stream, const ProjectState& project, const RelationshipEdge& edge) {
    stream << '{';
    writeJsonStringField(stream, "edgeId", edge.id);
    stream << ',';
    writeJsonStringField(stream, "kind", toString(edge.targetKind));
    stream << ',';
    writeJsonStringField(stream, "id", edge.targetId);
    stream << ',';
    writeJsonString(stream, "orderIndex");
    stream << ':';
    if (edge.orderIndex) {
        stream << *edge.orderIndex;
    } else {
        stream << "null";
    }
    stream << ',';
    writeJsonSizeArrayField(stream, "orderPath", edge.orderPath);
    writeEndpointSummaryFields(stream, project, edge.targetKind, edge.targetId);
    stream << '}';
}

void writeContainsChildArray(std::ostringstream& stream, const ProjectState& project, EndpointKind sourceKind, const std::string& sourceId) {
    const auto children = containsChildren(project, sourceKind, sourceId);
    stream << '[';
    for (std::size_t i = 0; i < children.size(); ++i) {
        if (i) {
            stream << ',';
        }
        writeContainsChildSummary(stream, project, *children[i]);
    }
    stream << ']';
}

void writeRecursiveDecompositionNode(std::ostringstream& stream, const ProjectState& project, EndpointKind kind, const std::string& id, int depth) {
    stream << '{';
    writeJsonStringField(stream, "kind", toString(kind));
    stream << ',';
    writeJsonStringField(stream, "id", id);
    writeEndpointSummaryFields(stream, project, kind, id);
    const auto children = depth >= 32 ? std::vector<const RelationshipEdge*>{} : containsChildren(project, kind, id);
    if (!children.empty()) {
        stream << ',';
        writeJsonString(stream, "children");
        stream << ":[";
        for (std::size_t i = 0; i < children.size(); ++i) {
            if (i) {
                stream << ',';
            }
            stream << '{';
            writeJsonStringField(stream, "edgeId", children[i]->id);
            stream << ',';
            writeJsonString(stream, "orderIndex");
            stream << ':';
            if (children[i]->orderIndex) {
                stream << *children[i]->orderIndex;
            } else {
                stream << "null";
            }
            stream << ',';
            writeJsonSizeArrayField(stream, "orderPath", children[i]->orderPath);
            stream << ',';
            writeJsonString(stream, "node");
            stream << ':';
            writeRecursiveDecompositionNode(stream, project, children[i]->targetKind, children[i]->targetId, depth + 1);
            stream << '}';
        }
        stream << ']';
    }
    stream << '}';
}

void writeProposalContextPrimitiveInventory(std::ostringstream& stream, const ProjectState& project, const ProjectGraphInspection& inspection) {
    std::map<std::string, int> sectionPurposes;
    std::map<std::string, int> subsectionFunctions;
    std::map<std::string, int> loopPolicies;
    std::map<std::string, int> canonicalPatternRoles;
    for (const auto& section : project.sections) {
        incrementCount(sectionPurposes, section.purpose);
        incrementCount(loopPolicies, section.loopPolicy);
    }
    for (const auto& skeleton : project.subsectionSkeletons) {
        incrementCount(subsectionFunctions, skeleton.function);
    }
    for (const auto& pattern : project.canonicalPatterns) {
        incrementCount(canonicalPatternRoles, pattern.instrumentRole);
    }

    writeJsonString(stream, "primitiveInventory");
    stream << ":{";
    writeJsonString(stream, "structural");
    stream << ":{";
    writeJsonNumberField(stream, "complete_song", project.completeSongId.empty() ? 0.0 : 1.0);
    stream << ',';
    writeJsonNumberField(stream, "sections", inspection.sectionCount);
    stream << ',';
    writeJsonNumberField(stream, "subsection_skeletons", inspection.subsectionSkeletonCount);
    stream << ',';
    writeJsonNumberField(stream, "instrument_role_tracks", inspection.trackCount);
    stream << ',';
    writeJsonNumberField(stream, "clips", inspection.clipCount);
    stream << ',';
    writeJsonNumberField(stream, "canonical_patterns", inspection.canonicalPatternCount);
    stream << ',';
    writeJsonNumberField(stream, "pattern_instances", inspection.patternInstanceCount);
    stream << ',';
    writeJsonNumberField(stream, "notes", inspection.noteCount);
    stream << "},";
    writeJsonString(stream, "lineage");
    stream << ":{";
    writeJsonNumberField(stream, "canonical_reuse", inspection.patternInstanceCount);
    stream << ',';
    writeJsonNumberField(stream, "repetition", inspection.repetitionEdgeCount);
    stream << ',';
    writeJsonNumberField(stream, "variation", inspection.variationEdgeCount);
    stream << ',';
    writeJsonNumberField(stream, "rhythmic_variation", inspection.rhythmicVariationEdgeCount);
    stream << ',';
    writeJsonNumberField(stream, "simplification", inspection.simplificationEdgeCount);
    stream << "},";
    writeJsonString(stream, "grouping");
    stream << ":{";
    writeJsonNumberField(stream, "pattern_collections", inspection.patternCollectionCount);
    stream << ',';
    writeJsonNumberField(stream, "section_families", inspection.sectionFamilyCount);
    stream << ',';
    writeJsonNumberField(stream, "variation_families", inspection.variationFamilyCount);
    stream << ',';
    writeJsonNumberField(stream, "call_response_groups", inspection.callResponseGroupCount);
    stream << ',';
    writeJsonNumberField(stream, "ordered_containers", static_cast<double>(std::count_if(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.type == EdgeType::Contains;
    })));
    stream << "},";
    writeJsonString(stream, "functions");
    stream << ":{";
    writeJsonString(stream, "sectionPurposes");
    stream << ':';
    writeJsonStringCountMap(stream, sectionPurposes);
    stream << ',';
    writeJsonString(stream, "subsectionFunctions");
    stream << ':';
    writeJsonStringCountMap(stream, subsectionFunctions);
    stream << ',';
    writeJsonString(stream, "loopPolicies");
    stream << ':';
    writeJsonStringCountMap(stream, loopPolicies);
    stream << ',';
    writeJsonString(stream, "canonicalPatternRoles");
    stream << ':';
    writeJsonStringCountMap(stream, canonicalPatternRoles);
    stream << "}}";
}

void writeProposalContextGenerationPipeline(std::ostringstream& stream, const ProjectState& project) {
    writeJsonString(stream, "generationPipeline");
    stream << ":[";
    bool wroteStep = false;
    auto writeStepSeparator = [&] {
        if (wroteStep) {
            stream << ',';
        }
        wroteStep = true;
    };

    writeStepSeparator();
    stream << '{';
    writeJsonStringField(stream, "function", "instantiate_complete_song");
    stream << ',';
    writeJsonStringField(stream, "outputKind", "complete_song");
    stream << ',';
    writeJsonStringField(stream, "outputId", project.completeSongId);
    stream << '}';

    writeStepSeparator();
    stream << '{';
    writeJsonStringField(stream, "function", "decompose_song_root");
    stream << ',';
    writeJsonStringField(stream, "sourceKind", "complete_song");
    stream << ',';
    writeJsonStringField(stream, "sourceId", project.completeSongId);
    const auto rootChildren = containsChildren(project, EndpointKind::CompleteSong, project.completeSongId);
    stream << ',';
    writeJsonNumberField(stream, "childCount", static_cast<double>(rootChildren.size()));
    stream << ',';
    writeJsonString(stream, "children");
    stream << ':';
    writeContainsChildArray(stream, project, EndpointKind::CompleteSong, project.completeSongId);
    stream << '}';

    for (const auto* sectionEdge : rootChildren) {
        if (sectionEdge->targetKind != EndpointKind::Section) {
            continue;
        }
        const auto sectionChildren = containsChildren(project, EndpointKind::Section, sectionEdge->targetId);
        writeStepSeparator();
        stream << '{';
        writeJsonStringField(stream, "function", "expand_section_container");
        stream << ',';
        writeJsonStringField(stream, "sourceKind", "section");
        stream << ',';
        writeJsonStringField(stream, "sourceId", sectionEdge->targetId);
        if (const auto* section = findSection(project, sectionEdge->targetId)) {
            stream << ',';
            writeJsonStringField(stream, "sectionPurpose", section->purpose);
            stream << ',';
            writeJsonStringField(stream, "loopPolicy", section->loopPolicy);
        }
        stream << ',';
        writeJsonNumberField(stream, "childCount", static_cast<double>(sectionChildren.size()));
        stream << ',';
        writeJsonString(stream, "children");
        stream << ':';
        writeContainsChildArray(stream, project, EndpointKind::Section, sectionEdge->targetId);
        stream << '}';

        for (const auto* child : sectionChildren) {
            if (child->targetKind == EndpointKind::SubsectionSkeleton) {
                const auto skeletonChildren = containsChildren(project, EndpointKind::SubsectionSkeleton, child->targetId);
                writeStepSeparator();
                stream << '{';
                writeJsonStringField(stream, "function", "expand_subsection_skeleton");
                stream << ',';
                writeJsonStringField(stream, "sourceKind", "subsection_skeleton");
                stream << ',';
                writeJsonStringField(stream, "sourceId", child->targetId);
                if (const auto* skeleton = findSubsectionSkeleton(project, child->targetId)) {
                    stream << ',';
                    writeJsonStringField(stream, "subsectionFunction", skeleton->function);
                }
                stream << ',';
                writeJsonNumberField(stream, "childCount", static_cast<double>(skeletonChildren.size()));
                stream << ',';
                writeJsonString(stream, "children");
                stream << ':';
                writeContainsChildArray(stream, project, EndpointKind::SubsectionSkeleton, child->targetId);
                stream << '}';

                for (const auto* skeletonChild : skeletonChildren) {
                    if (skeletonChild->targetKind != EndpointKind::InstrumentRole) {
                        continue;
                    }
                    writeStepSeparator();
                    stream << '{';
                    writeJsonStringField(stream, "function", "resolve_role_layer");
                    stream << ',';
                    writeJsonStringField(stream, "sourceKind", "instrument_role");
                    stream << ',';
                    writeJsonStringField(stream, "sourceId", skeletonChild->targetId);
                    if (const auto* track = findTrack(project, skeletonChild->targetId)) {
                        stream << ',';
                        writeJsonStringField(stream, "role", track->role);
                    }
                    const auto roleChildren = containsChildren(project, EndpointKind::InstrumentRole, skeletonChild->targetId);
                    stream << ',';
                    writeJsonNumberField(stream, "childCount", static_cast<double>(roleChildren.size()));
                    stream << ',';
                    writeJsonString(stream, "children");
                    stream << ':';
                    writeContainsChildArray(stream, project, EndpointKind::InstrumentRole, skeletonChild->targetId);
                    stream << '}';
                }
            } else if (child->targetKind == EndpointKind::InstrumentRole) {
                writeStepSeparator();
                stream << '{';
                writeJsonStringField(stream, "function", "resolve_role_layer");
                stream << ',';
                writeJsonStringField(stream, "sourceKind", "instrument_role");
                stream << ',';
                writeJsonStringField(stream, "sourceId", child->targetId);
                if (const auto* track = findTrack(project, child->targetId)) {
                    stream << ',';
                    writeJsonStringField(stream, "role", track->role);
                }
                const auto roleChildren = containsChildren(project, EndpointKind::InstrumentRole, child->targetId);
                stream << ',';
                writeJsonNumberField(stream, "childCount", static_cast<double>(roleChildren.size()));
                stream << ',';
                writeJsonString(stream, "children");
                stream << ':';
                writeContainsChildArray(stream, project, EndpointKind::InstrumentRole, child->targetId);
                stream << '}';
            }
        }
    }

    writeStepSeparator();
    stream << '{';
    writeJsonStringField(stream, "function", "resolve_leaf_material");
    stream << ',';
    writeJsonNumberField(stream, "committedNoteCount", committedNoteCount(project));
    stream << ',';
    writeJsonNumberField(stream, "patternInstanceCount", static_cast<double>(project.patternInstances.size()));
    stream << '}';
    stream << ']';
}

std::string lowercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

bool catalogSectionMatchesRole(const CatalogSectionPreview& section, const std::string& role) {
    std::string roleLower = lowercase(role);
    if (roleLower.empty()) {
        return false;
    }
    return std::any_of(section.roleAssetLabels.begin(), section.roleAssetLabels.end(), [&](const std::string& label) {
        return lowercase(label).find(roleLower) != std::string::npos;
    });
}

std::vector<CatalogSectionPreview> matchingCatalogSections(const CatalogSongPreview& song, const std::string& role,
    const std::string& sectionPurpose, std::size_t limit) {
    std::vector<CatalogSectionPreview> matches;
    auto appendMatches = [&](bool requirePurpose, bool requireRole) {
        for (const auto& section : song.sectionPlans) {
            if (matches.size() >= limit) {
                return;
            }
            bool purposeMatches = !requirePurpose || section.sectionPurpose == sectionPurpose;
            bool roleMatches = !requireRole || catalogSectionMatchesRole(section, role);
            if (purposeMatches && roleMatches) {
                bool alreadyAdded = std::any_of(matches.begin(), matches.end(), [&](const CatalogSectionPreview& existing) {
                    return existing.id == section.id;
                });
                if (!alreadyAdded) {
                    matches.push_back(section);
                }
            }
        }
    };
    appendMatches(true, true);
    appendMatches(true, false);
    appendMatches(false, true);
    return matches;
}

void writeCatalogSectionPreview(std::ostringstream& stream, const CatalogSectionPreview& section) {
    stream << '{';
    writeJsonStringField(stream, "sectionPatternId", section.id);
    stream << ',';
    writeJsonStringField(stream, "sectionName", section.name);
    stream << ',';
    writeJsonStringField(stream, "sectionPurpose", section.sectionPurpose);
    stream << ',';
    writeJsonStringField(stream, "loopPolicy", section.loopPolicy);
    stream << ',';
    writeJsonStringField(stream, "sectionFamilyId", section.sectionFamilyId);
    stream << ',';
    writeJsonStringField(stream, "sectionFamilyMode", section.sectionFamilyMode);
    stream << ',';
    writeJsonStringField(stream, "sectionSkeletonId", section.sectionSkeletonId);
    stream << ',';
    writeJsonStringArrayField(stream, "roleAssetLabels", section.roleAssetLabels);
    stream << '}';
}

void writeCatalogPatternPreview(std::ostringstream& stream, const CatalogPatternPreview& pattern) {
    stream << '{';
    writeJsonStringField(stream, "id", pattern.id);
    stream << ',';
    writeJsonStringField(stream, "name", pattern.name);
    stream << ',';
    writeJsonStringField(stream, "primitiveType", pattern.primitiveType);
    stream << ',';
    writeJsonStringField(stream, "containerKind", pattern.containerKind);
    stream << ',';
    writeJsonStringField(stream, "sectionPurpose", pattern.sectionPurpose);
    stream << ',';
    writeJsonStringField(stream, "subsectionFunction", pattern.subsectionFunction);
    stream << ',';
    writeJsonStringField(stream, "loopPolicy", pattern.loopPolicy);
    stream << ',';
    writeJsonStringArrayField(stream, "orderedChildPatternIds", pattern.orderedChildPatternIds);
    stream << ',';
    writeJsonString(stream, "harmonicFingerprint");
    stream << ":{";
    writeJsonNumberField(stream, "noteCount", pattern.harmonicNoteCount);
    stream << ',';
    writeJsonNumberField(stream, "bassPitchClass", pattern.bassPitchClass);
    stream << ',';
    writeJsonNumberField(stream, "strongestPitchClass", pattern.strongestPitchClass);
    stream << '}';
    if (pattern.rhythmicFingerprint.present) {
        stream << ',';
        writeJsonString(stream, "rhythmicFingerprint");
        stream << ":{";
        writeJsonNumberField(stream, "noteCount", pattern.rhythmicFingerprint.noteCount);
        stream << ',';
        writeJsonNumberField(stream, "spanTicks", pattern.rhythmicFingerprint.spanTicks);
        stream << ',';
        writeJsonNumberField(stream, "totalDurationTicks", pattern.rhythmicFingerprint.totalDurationTicks);
        stream << ',';
        writeJsonNumberField(stream, "smallestGridTicks", pattern.rhythmicFingerprint.smallestGridTicks);
        stream << ',';
        writeJsonString(stream, "uniqueDurationTicks");
        stream << ':';
        writeJsonIntArray(stream, pattern.rhythmicFingerprint.uniqueDurationTicks);
        stream << ',';
        writeJsonString(stream, "durationTickCounts");
        stream << ':';
        writeJsonStringIntMap(stream, pattern.rhythmicFingerprint.durationTickCounts);
        stream << ',';
        writeJsonString(stream, "onsetIntervalTicks");
        stream << ':';
        writeJsonIntArray(stream, pattern.rhythmicFingerprint.onsetIntervalTicks);
        stream << '}';
    }
    stream << '}';
}

void writeCatalogPatternInstancePreview(std::ostringstream& stream, const CatalogPatternInstancePreview& instance) {
    stream << '{';
    writeJsonStringField(stream, "id", instance.id);
    stream << ',';
    writeJsonStringField(stream, "sourcePatternId", instance.sourcePatternId);
    stream << ',';
    writeJsonStringField(stream, "canonicalPatternId", instance.canonicalPatternId);
    stream << ',';
    writeJsonStringField(stream, "materialRole", instance.materialRole);
    stream << ',';
    writeJsonStringField(stream, "primitiveType", instance.primitiveType);
    stream << ',';
    writeJsonSizeArrayField(stream, "orderPath", instance.orderPath);
    stream << '}';
}

void writeCatalogRelationshipPreview(std::ostringstream& stream, const CatalogRelationshipPreview& edge) {
    stream << '{';
    writeJsonStringField(stream, "edgeType", edge.edgeType);
    stream << ',';
    writeJsonStringField(stream, "oldType", edge.oldType);
    stream << ',';
    writeJsonStringField(stream, "sourceId", edge.sourceId);
    stream << ',';
    writeJsonStringField(stream, "targetId", edge.targetId);
    stream << ',';
    writeJsonStringField(stream, "scope", edge.scope);
    stream << ',';
    writeJsonStringField(stream, "label", edge.label);
    stream << '}';
}

void writeCatalogSourceSettingsPreview(std::ostringstream& stream, const CatalogSourceSettingsPreview& ref) {
    stream << '{';
    writeJsonStringField(stream, "settingsPath", ref.settingsPath);
    stream << ',';
    writeJsonBoolField(stream, "exists", ref.exists);
    stream << ',';
    writeJsonStringField(stream, "title", ref.title);
    stream << ',';
    writeJsonStringField(stream, "scale", ref.scale);
    stream << ',';
    writeJsonStringField(stream, "copyMode", ref.copyMode);
    stream << ',';
    writeJsonStringField(stream, "snapMode", ref.snapMode);
    stream << ',';
    writeJsonNumberField(stream, "patternCount", ref.patternCount);
    stream << '}';
}

void writeCatalogDetailEvidence(std::ostringstream& stream, const CatalogPreview& catalog, const std::string& role,
    const std::string& sectionPurpose, std::size_t songLimit = 3) {
    stream << '[';
    const std::size_t count = std::min(songLimit, catalog.songs.size());
    for (std::size_t i = 0; i < count; ++i) {
        if (i) {
            stream << ',';
        }
        const auto& song = catalog.songs[i];
        const auto matchingSections = matchingCatalogSections(song, role, sectionPurpose, 3);
        stream << '{';
        writeJsonStringField(stream, "songId", song.songId);
        stream << ',';
        writeJsonStringField(stream, "label", song.label);
        stream << ',';
        writeJsonNumberField(stream, "sections", song.sections);
        stream << ',';
        writeJsonNumberField(stream, "patterns", song.patterns);
        stream << ',';
        writeJsonNumberField(stream, "patternInstances", song.patternInstances);
        stream << ',';
        writeJsonNumberField(stream, "relationships", song.relationships);
        stream << ',';
        writeJsonNumberField(stream, "collections", song.collections);
        stream << ',';
        writeJsonString(stream, "matchingSections");
        stream << ':';
        stream << '[';
        for (std::size_t j = 0; j < matchingSections.size(); ++j) {
            if (j) {
                stream << ',';
            }
            writeCatalogSectionPreview(stream, matchingSections[j]);
        }
        stream << "],";
        writeJsonString(stream, "patternDetails");
        stream << ':';
        stream << '[';
        for (std::size_t j = 0; j < std::min<std::size_t>(song.patternDetails.size(), 5); ++j) {
            if (j) {
                stream << ',';
            }
            writeCatalogPatternPreview(stream, song.patternDetails[j]);
        }
        stream << "],";
        writeJsonString(stream, "patternInstanceDetails");
        stream << ':';
        stream << '[';
        for (std::size_t j = 0; j < std::min<std::size_t>(song.patternInstanceDetails.size(), 5); ++j) {
            if (j) {
                stream << ',';
            }
            writeCatalogPatternInstancePreview(stream, song.patternInstanceDetails[j]);
        }
        stream << "],";
        writeJsonString(stream, "relationshipEdges");
        stream << ':';
        stream << '[';
        for (std::size_t j = 0; j < std::min<std::size_t>(song.relationshipEdges.size(), 8); ++j) {
            if (j) {
                stream << ',';
            }
            writeCatalogRelationshipPreview(stream, song.relationshipEdges[j]);
        }
        stream << "],";
        writeJsonString(stream, "sourceSettingsRefs");
        stream << ':';
        stream << '[';
        for (std::size_t j = 0; j < std::min<std::size_t>(song.sourceSettingsRefs.size(), 3); ++j) {
            if (j) {
                stream << ',';
            }
            writeCatalogSourceSettingsPreview(stream, song.sourceSettingsRefs[j]);
        }
        stream << "]}";
    }
    stream << ']';
}

Clip* findClip(ProjectState& project, const std::string& sectionId, const std::string& trackId) {
    auto clip = std::find_if(project.clips.begin(), project.clips.end(), [&](const Clip& candidate) {
        return candidate.sectionId == sectionId && candidate.trackId == trackId;
    });
    if (clip == project.clips.end()) {
        return nullptr;
    }
    return &*clip;
}

Clip* findClipById(ProjectState& project, const std::string& clipId) {
    auto clip = std::find_if(project.clips.begin(), project.clips.end(), [&](const Clip& candidate) {
        return candidate.id == clipId;
    });
    if (clip == project.clips.end()) {
        return nullptr;
    }
    return &*clip;
}

const Section* findSection(const ProjectState& project, const std::string& sectionId) {
    auto section = std::find_if(project.sections.begin(), project.sections.end(), [&](const Section& candidate) {
        return candidate.id == sectionId;
    });
    if (section == project.sections.end()) {
        return nullptr;
    }
    return &*section;
}

const SectionAssetManifest* findSectionAssetManifest(const ProjectState& project, const std::string& sectionId) {
    auto manifest = std::find_if(project.sectionAssetManifests.begin(), project.sectionAssetManifests.end(), [&](const SectionAssetManifest& candidate) {
        return candidate.sectionId == sectionId;
    });
    if (manifest == project.sectionAssetManifests.end()) {
        return nullptr;
    }
    return &*manifest;
}

SectionAssetManifest* findMutableSectionAssetManifest(ProjectState& project, const std::string& sectionId) {
    auto manifest = std::find_if(project.sectionAssetManifests.begin(), project.sectionAssetManifests.end(), [&](const SectionAssetManifest& candidate) {
        return candidate.sectionId == sectionId;
    });
    if (manifest == project.sectionAssetManifests.end()) {
        return nullptr;
    }
    return &*manifest;
}

bool hasTrack(const ProjectState& project, const std::string& trackId) {
    return std::any_of(project.tracks.begin(), project.tracks.end(), [&](const InstrumentRoleTrack& track) {
        return track.id == trackId;
    });
}

const InstrumentRoleTrack* findTrack(const ProjectState& project, const std::string& trackId) {
    auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const InstrumentRoleTrack& candidate) {
        return candidate.id == trackId;
    });
    if (track == project.tracks.end()) {
        return nullptr;
    }
    return &*track;
}

InstrumentRoleTrack* findMutableTrack(ProjectState& project, const std::string& trackId) {
    auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const InstrumentRoleTrack& candidate) {
        return candidate.id == trackId;
    });
    if (track == project.tracks.end()) {
        return nullptr;
    }
    return &*track;
}

bool hasRawPerformanceEvent(const ProjectState& project, const std::string& eventId) {
    return std::any_of(project.rawPerformanceEvents.begin(), project.rawPerformanceEvents.end(), [&](const RawPerformanceEvent& event) {
        return event.id == eventId;
    });
}

const RawPerformanceEvent* findRawPerformanceEvent(const ProjectState& project, const std::string& eventId) {
    auto event = std::find_if(project.rawPerformanceEvents.begin(), project.rawPerformanceEvents.end(), [&](const RawPerformanceEvent& candidate) {
        return candidate.id == eventId;
    });
    return event == project.rawPerformanceEvents.end() ? nullptr : &*event;
}

bool hasNote(const ProjectState& project, const std::string& noteId) {
    for (const auto& clip : project.clips) {
        if (std::any_of(clip.notes.begin(), clip.notes.end(), [&](const NoteEvent& note) {
                return note.id == noteId;
            })) {
            return true;
        }
        for (const auto& takeLane : clip.takeLanes) {
            if (std::any_of(takeLane.notes.begin(), takeLane.notes.end(), [&](const NoteEvent& note) {
                    return note.id == noteId;
                })) {
                return true;
            }
        }
    }
    return false;
}

bool hasProposal(const ProjectState& project, const std::string& proposalId) {
    return std::any_of(project.proposals.begin(), project.proposals.end(), [&](const Proposal& proposal) {
        return proposal.id == proposalId;
    });
}

Proposal* findProposal(ProjectState& project, const std::string& proposalId) {
    auto proposal = std::find_if(project.proposals.begin(), project.proposals.end(), [&](const Proposal& candidate) {
        return candidate.id == proposalId;
    });
    if (proposal == project.proposals.end()) {
        return nullptr;
    }
    return &*proposal;
}

const Proposal* findProposal(const ProjectState& project, const std::string& proposalId) {
    auto proposal = std::find_if(project.proposals.begin(), project.proposals.end(), [&](const Proposal& candidate) {
        return candidate.id == proposalId;
    });
    if (proposal == project.proposals.end()) {
        return nullptr;
    }
    return &*proposal;
}

bool hasClip(const ProjectState& project, const std::string& clipId) {
    return std::any_of(project.clips.begin(), project.clips.end(), [&](const Clip& clip) {
        return clip.id == clipId;
    });
}

bool hasCatalogSource(const ProjectState& project, const std::string& catalogSourceId) {
    return std::any_of(project.catalogSources.begin(), project.catalogSources.end(), [&](const CatalogSource& source) {
        return source.id == catalogSourceId;
    });
}

bool hasSubsectionSkeleton(const ProjectState& project, const std::string& skeletonId) {
    return std::any_of(project.subsectionSkeletons.begin(), project.subsectionSkeletons.end(), [&](const SubsectionSkeleton& skeleton) {
        return skeleton.id == skeletonId;
    });
}

bool hasCanonicalPattern(const ProjectState& project, const std::string& patternId) {
    return std::any_of(project.canonicalPatterns.begin(), project.canonicalPatterns.end(), [&](const CanonicalPattern& pattern) {
        return pattern.id == patternId;
    });
}

bool hasPatternInstance(const ProjectState& project, const std::string& patternInstanceId) {
    return std::any_of(project.patternInstances.begin(), project.patternInstances.end(), [&](const PatternInstance& instance) {
        return instance.id == patternInstanceId;
    });
}

bool hasPatternCollection(const ProjectState& project, const std::string& collectionId) {
    return std::any_of(project.patternCollections.begin(), project.patternCollections.end(), [&](const PatternCollection& collection) {
        return collection.id == collectionId;
    });
}

const PatternCollection* findPatternCollection(const ProjectState& project, const std::string& collectionId) {
    auto collection = std::find_if(project.patternCollections.begin(), project.patternCollections.end(), [&](const PatternCollection& candidate) {
        return candidate.id == collectionId;
    });
    if (collection == project.patternCollections.end()) {
        return nullptr;
    }
    return &*collection;
}

PatternCollection* findMutablePatternCollection(ProjectState& project, const std::string& collectionId) {
    auto collection = std::find_if(project.patternCollections.begin(), project.patternCollections.end(), [&](const PatternCollection& candidate) {
        return candidate.id == collectionId;
    });
    if (collection == project.patternCollections.end()) {
        return nullptr;
    }
    return &*collection;
}

bool hasSectionFamily(const ProjectState& project, const std::string& familyId) {
    return std::any_of(project.sectionFamilies.begin(), project.sectionFamilies.end(), [&](const SectionFamily& family) {
        return family.id == familyId;
    });
}

const SectionFamily* findSectionFamily(const ProjectState& project, const std::string& familyId) {
    auto family = std::find_if(project.sectionFamilies.begin(), project.sectionFamilies.end(), [&](const SectionFamily& candidate) {
        return candidate.id == familyId;
    });
    if (family == project.sectionFamilies.end()) {
        return nullptr;
    }
    return &*family;
}

SectionFamily* findMutableSectionFamily(ProjectState& project, const std::string& familyId) {
    auto family = std::find_if(project.sectionFamilies.begin(), project.sectionFamilies.end(), [&](const SectionFamily& candidate) {
        return candidate.id == familyId;
    });
    if (family == project.sectionFamilies.end()) {
        return nullptr;
    }
    return &*family;
}

bool hasVariationFamily(const ProjectState& project, const std::string& familyId) {
    return std::any_of(project.variationFamilies.begin(), project.variationFamilies.end(), [&](const VariationFamily& family) {
        return family.id == familyId;
    });
}

const VariationFamily* findVariationFamily(const ProjectState& project, const std::string& familyId) {
    auto family = std::find_if(project.variationFamilies.begin(), project.variationFamilies.end(), [&](const VariationFamily& candidate) {
        return candidate.id == familyId;
    });
    if (family == project.variationFamilies.end()) {
        return nullptr;
    }
    return &*family;
}

VariationFamily* findMutableVariationFamily(ProjectState& project, const std::string& familyId) {
    auto family = std::find_if(project.variationFamilies.begin(), project.variationFamilies.end(), [&](const VariationFamily& candidate) {
        return candidate.id == familyId;
    });
    if (family == project.variationFamilies.end()) {
        return nullptr;
    }
    return &*family;
}

bool hasCallResponseGroup(const ProjectState& project, const std::string& groupId) {
    return std::any_of(project.callResponseGroups.begin(), project.callResponseGroups.end(), [&](const CallResponseGroup& group) {
        return group.id == groupId;
    });
}

const CallResponseGroup* findCallResponseGroup(const ProjectState& project, const std::string& groupId) {
    auto group = std::find_if(project.callResponseGroups.begin(), project.callResponseGroups.end(), [&](const CallResponseGroup& candidate) {
        return candidate.id == groupId;
    });
    if (group == project.callResponseGroups.end()) {
        return nullptr;
    }
    return &*group;
}

CallResponseGroup* findMutableCallResponseGroup(ProjectState& project, const std::string& groupId) {
    auto group = std::find_if(project.callResponseGroups.begin(), project.callResponseGroups.end(), [&](const CallResponseGroup& candidate) {
        return candidate.id == groupId;
    });
    if (group == project.callResponseGroups.end()) {
        return nullptr;
    }
    return &*group;
}

bool hasContainsEdge(const ProjectState& project, EndpointKind sourceKind, const std::string& sourceId,
    EndpointKind targetKind, const std::string& targetId) {
    return std::any_of(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
        return edge.type == EdgeType::Contains
            && edge.sourceKind == sourceKind
            && edge.sourceId == sourceId
            && edge.targetKind == targetKind
            && edge.targetId == targetId;
    });
}

bool hasRelationshipId(const ProjectState& project, const std::string& relationshipId) {
    return std::any_of(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
        return edge.id == relationshipId;
    });
}

std::vector<std::size_t> childOrderPath(const ProjectState& project, const std::string& parentId, std::size_t childIndex) {
    for (const auto& edge : project.relationships) {
        if (edge.type == EdgeType::Contains && edge.targetId == parentId && !edge.orderPath.empty()) {
            auto path = edge.orderPath;
            path.push_back(childIndex);
            return path;
        }
    }
    return {childIndex};
}

std::optional<std::vector<std::size_t>> parentOrderPath(const ProjectState& project, EndpointKind kind, const std::string& id) {
    for (const auto& edge : project.relationships) {
        if (edge.type == EdgeType::Contains
            && edge.targetKind == kind
            && edge.targetId == id
            && !edge.orderPath.empty()) {
            return edge.orderPath;
        }
    }
    return std::nullopt;
}

std::optional<bool> endpointExists(const ProjectState& project, EndpointKind kind, const std::string& id) {
    switch (kind) {
    case EndpointKind::CompleteSong:
        return id == project.completeSongId;
    case EndpointKind::Section:
        return findSection(project, id) != nullptr;
    case EndpointKind::SubsectionSkeleton:
        return hasSubsectionSkeleton(project, id);
    case EndpointKind::InstrumentRole:
        return hasTrack(project, id);
    case EndpointKind::Clip:
        return hasClip(project, id);
    case EndpointKind::CanonicalPattern:
        return hasCanonicalPattern(project, id);
    case EndpointKind::PatternInstance:
        return hasPatternInstance(project, id);
    case EndpointKind::SectionFamily:
        return hasSectionFamily(project, id);
    case EndpointKind::VariationFamily:
        return hasVariationFamily(project, id);
    case EndpointKind::CallResponseGroup:
        return hasCallResponseGroup(project, id);
    case EndpointKind::PatternCollection:
        return hasPatternCollection(project, id);
    case EndpointKind::Note:
        return hasNote(project, id);
    case EndpointKind::Proposal:
        return hasProposal(project, id);
    case EndpointKind::CatalogSource:
        return hasCatalogSource(project, id);
    default:
        return std::nullopt;
    }
}

std::string nextNoteId(const ProjectState& project) {
    std::size_t index = 1;
    auto noteIdInUse = [&](const std::string& candidate) {
        for (const auto& clip : project.clips) {
            for (const auto& note : clip.notes) {
                if (note.id == candidate || note.id.rfind(candidate + ":", 0) == 0) {
                    return true;
                }
            }
            for (const auto& takeLane : clip.takeLanes) {
                for (const auto& note : takeLane.notes) {
                    if (note.id == candidate || note.id.rfind(candidate + ":", 0) == 0) {
                        return true;
                    }
                }
            }
        }
        return false;
    };
    while (noteIdInUse("note:" + std::to_string(index))) {
        ++index;
    }
    return "note:" + std::to_string(index);
}

std::string nextRawEventId(const ProjectState& project, const std::string& type) {
    return "raw:" + type + ":" + std::to_string(project.rawPerformanceEvents.size() + 1);
}

std::string nextCommandId(const ProjectState& project) {
    return "command:" + std::to_string(project.commandLog.size() + 1);
}

std::string projectIdToken(std::string value) {
    constexpr std::string_view projectPrefix = "project:";
    if (value.rfind(projectPrefix, 0) == 0) {
        value = value.substr(projectPrefix.size());
    }

    std::string token;
    token.reserve(value.size());
    bool lastWasSeparator = false;
    for (unsigned char character : value) {
        if (std::isalnum(character)) {
            token.push_back(static_cast<char>(std::tolower(character)));
            lastWasSeparator = false;
        } else if (!lastWasSeparator && !token.empty()) {
            token.push_back('-');
            lastWasSeparator = true;
        }
    }
    while (!token.empty() && token.back() == '-') {
        token.pop_back();
    }
    return token.empty() ? "untitled" : token;
}

std::size_t nextRootSectionIndex(const ProjectState& project) {
    std::size_t index = 0;
    for (const auto& edge : project.relationships) {
        if (edge.type == EdgeType::Contains
            && edge.sourceKind == EndpointKind::CompleteSong
            && edge.sourceId == project.completeSongId
            && edge.targetKind == EndpointKind::Section
            && edge.orderIndex.has_value()) {
            index = std::max(index, *edge.orderIndex + 1);
        }
    }
    return index;
}

std::size_t nextContainsChildIndex(const ProjectState& project, EndpointKind sourceKind, const std::string& sourceId) {
    std::size_t index = 0;
    for (const auto& edge : project.relationships) {
        if (edge.type == EdgeType::Contains
            && edge.sourceKind == sourceKind
            && edge.sourceId == sourceId
            && edge.orderIndex.has_value()) {
            index = std::max(index, *edge.orderIndex + 1);
        }
    }
    return index;
}

bool sectionLoopOverlapsOtherSection(const ProjectState& project, const std::string& sectionId, LoopRange loop) {
    for (const auto& section : project.sections) {
        if (section.id == sectionId) {
            continue;
        }
        if (loop.startBeat < section.loop.endBeat && section.loop.startBeat < loop.endBeat) {
            return true;
        }
    }
    return false;
}

bool hasNonWhitespace(std::string_view value) {
    return std::any_of(value.begin(), value.end(), [](unsigned char ch) {
        return std::isspace(ch) == 0;
    });
}

double normalizeBeatToLoop(double beat, LoopRange loop) {
    double length = loop.endBeat - loop.startBeat;
    double normalized = beat;
    while (normalized < loop.startBeat - kBeatEpsilon) {
        normalized += length;
    }
    while (normalized >= loop.endBeat - kBeatEpsilon) {
        normalized -= length;
    }
    return normalized;
}

bool beatInHalfOpenWindow(double beat, double startBeat, double endBeat) {
    return beat >= startBeat - kBeatEpsilon && beat < endBeat - kBeatEpsilon;
}

TakeLane* activeTakeLane(Clip& clip) {
    auto take = std::find_if(clip.takeLanes.begin(), clip.takeLanes.end(), [](const TakeLane& candidate) {
        return candidate.active;
    });
    return take == clip.takeLanes.end() ? nullptr : &*take;
}

const TakeLane* activeTakeLane(const Clip& clip) {
    auto take = std::find_if(clip.takeLanes.begin(), clip.takeLanes.end(), [](const TakeLane& candidate) {
        return candidate.active;
    });
    return take == clip.takeLanes.end() ? nullptr : &*take;
}

const std::vector<NoteEvent>& playableClipNotes(const Clip& clip) {
    if (const TakeLane* takeLane = activeTakeLane(clip)) {
        return takeLane->notes;
    }
    return clip.notes;
}

struct ProposalContextMusicalQuery {
    std::string source = "none";
    int ticksPerBeat = 384;
    std::size_t noteCount = 0;
    std::vector<int> pitchClasses;
    std::vector<int> durationTicks;
    std::vector<int> onsetIntervalTicks;
};

int noteBeatToProposalContextTick(double beat) {
    return static_cast<int>(std::llround(beat * 384.0));
}

int normalizedPitchClass(int pitch) {
    int pitchClass = pitch % 12;
    if (pitchClass < 0) {
        pitchClass += 12;
    }
    return pitchClass;
}

ProposalContextMusicalQuery currentTrackMusicalQuery(
    const ProjectState& project,
    const std::string& sectionId,
    const std::string& trackId) {
    ProposalContextMusicalQuery query;
    std::set<int> pitchClasses;
    std::set<int> durationTicks;
    std::vector<int> startTicks;

    for (const auto& clip : project.clips) {
        if (clip.sectionId != sectionId || clip.trackId != trackId) {
            continue;
        }
        const auto& notes = playableClipNotes(clip);
        query.noteCount += notes.size();
        for (const auto& note : notes) {
            pitchClasses.insert(normalizedPitchClass(note.pitch));
            const int duration = noteBeatToProposalContextTick(note.durationBeats);
            if (duration > 0) {
                durationTicks.insert(duration);
            }
            startTicks.push_back(noteBeatToProposalContextTick(note.startBeat));
        }
    }

    std::sort(startTicks.begin(), startTicks.end());
    startTicks.erase(std::unique(startTicks.begin(), startTicks.end()), startTicks.end());
    std::set<int> onsetIntervalTicks;
    for (std::size_t i = 1; i < startTicks.size(); ++i) {
        const int interval = startTicks[i] - startTicks[i - 1];
        if (interval > 0) {
            onsetIntervalTicks.insert(interval);
        }
    }

    if (query.noteCount > 0) {
        query.source = "current_target_track_notes";
    }
    query.pitchClasses.assign(pitchClasses.begin(), pitchClasses.end());
    query.durationTicks.assign(durationTicks.begin(), durationTicks.end());
    query.onsetIntervalTicks.assign(onsetIntervalTicks.begin(), onsetIntervalTicks.end());
    return query;
}

void writeProposalContextMusicalQuery(std::ostringstream& stream, const ProposalContextMusicalQuery& query) {
    stream << '{';
    writeJsonStringField(stream, "source", query.source);
    stream << ',';
    writeJsonNumberField(stream, "ticksPerBeat", query.ticksPerBeat);
    stream << ',';
    writeJsonNumberField(stream, "noteCount", static_cast<double>(query.noteCount));
    stream << ',';
    writeJsonString(stream, "pitchClasses");
    stream << ':';
    writeJsonIntArray(stream, query.pitchClasses);
    stream << ',';
    writeJsonString(stream, "durationTicks");
    stream << ':';
    writeJsonIntArray(stream, query.durationTicks);
    stream << ',';
    writeJsonString(stream, "onsetIntervalTicks");
    stream << ':';
    writeJsonIntArray(stream, query.onsetIntervalTicks);
    stream << '}';
}

NoteEvent* findMutableNote(ProjectState& project, const std::string& noteId) {
    for (auto& clip : project.clips) {
        auto note = std::find_if(clip.notes.begin(), clip.notes.end(), [&](const NoteEvent& candidate) {
            return candidate.id == noteId;
        });
        if (note != clip.notes.end()) {
            return &*note;
        }
        for (auto& takeLane : clip.takeLanes) {
            auto takeNote = std::find_if(takeLane.notes.begin(), takeLane.notes.end(), [&](const NoteEvent& candidate) {
                return candidate.id == noteId;
            });
            if (takeNote != takeLane.notes.end()) {
                return &*takeNote;
            }
        }
    }
    return nullptr;
}

std::vector<std::string> validatedUniqueNoteSelection(ProjectState& project, const std::vector<std::string>& noteIds) {
    if (noteIds.empty()) {
        throw std::invalid_argument("note selection cannot be empty");
    }

    std::set<std::string> seen;
    std::vector<std::string> unique;
    unique.reserve(noteIds.size());
    for (const auto& noteId : noteIds) {
        if (noteId.empty()) {
            throw std::invalid_argument("note id cannot be empty");
        }
        if (!seen.insert(noteId).second) {
            throw std::invalid_argument("note selection contains duplicate ids");
        }
        if (!findMutableNote(project, noteId)) {
            throw std::invalid_argument("note not found: " + noteId);
        }
        unique.push_back(noteId);
    }
    return unique;
}

void validateEditableNoteValues(int pitch, int velocity, double startBeat, double durationBeats) {
    if (pitch < 0 || pitch > 127) {
        throw std::invalid_argument("note pitch must be 0..127");
    }
    if (velocity < 1 || velocity > 127) {
        throw std::invalid_argument("note velocity must be 1..127");
    }
    if (!std::isfinite(startBeat) || startBeat < 0.0) {
        throw std::invalid_argument("note startBeat must be finite and non-negative");
    }
    if (!std::isfinite(durationBeats) || durationBeats <= 0.0) {
        throw std::invalid_argument("note duration must be positive");
    }
}

bool removeNoteWithoutCommand(ProjectState& project, const std::string& noteId) {
    bool removed = false;
    for (auto& clip : project.clips) {
        auto originalSize = clip.notes.size();
        clip.notes.erase(std::remove_if(clip.notes.begin(), clip.notes.end(), [&](const NoteEvent& note) {
            return note.id == noteId;
        }), clip.notes.end());
        removed = removed || clip.notes.size() != originalSize;
        for (auto& takeLane : clip.takeLanes) {
            auto originalTakeSize = takeLane.notes.size();
            takeLane.notes.erase(std::remove_if(takeLane.notes.begin(), takeLane.notes.end(), [&](const NoteEvent& note) {
                return note.id == noteId;
            }), takeLane.notes.end());
            removed = removed || takeLane.notes.size() != originalTakeSize;
        }
    }

    if (removed) {
        project.relationships.erase(std::remove_if(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
            return (edge.sourceKind == EndpointKind::Note && edge.sourceId == noteId)
                || (edge.targetKind == EndpointKind::Note && edge.targetId == noteId);
        }), project.relationships.end());
    }
    return removed;
}

void writeNote(std::ostringstream& stream, const NoteEvent& note) {
    writeString(stream, note.id);
    writeInt(stream, note.pitch);
    writeInt(stream, note.velocity);
    writeDouble(stream, note.startBeat);
    writeDouble(stream, note.durationBeats);
    writeString(stream, note.source);
    writeStringVector(stream, note.provenanceIds);
    writeStringVector(stream, note.rawPerformanceEventIds);
}

NoteEvent readNote(std::istringstream& stream) {
    NoteEvent note;
    note.id = readString(stream, "note id");
    note.pitch = readInt(stream, "note pitch");
    note.velocity = readInt(stream, "note velocity");
    note.startBeat = readDouble(stream, "note startBeat");
    note.durationBeats = readDouble(stream, "note durationBeats");
    note.source = readString(stream, "note source");
    note.provenanceIds = readStringVector(stream, "note provenanceIds");
    note.rawPerformanceEventIds = readStringVector(stream, "note rawPerformanceEventIds");
    return note;
}

void writeRelationship(std::ostringstream& stream, const RelationshipEdge& edge) {
    writeString(stream, edge.id);
    writeString(stream, toString(edge.type));
    writeString(stream, toString(edge.sourceKind));
    writeString(stream, edge.sourceId);
    writeString(stream, toString(edge.targetKind));
    writeString(stream, edge.targetId);
    stream << (edge.orderIndex.has_value() ? 1 : 0) << '\n';
    if (edge.orderIndex.has_value()) {
        writeSize(stream, *edge.orderIndex);
    }
    writeSizeVector(stream, edge.orderPath);
    writeString(stream, edge.evidence);
}

RelationshipEdge readRelationship(std::istringstream& stream) {
    RelationshipEdge edge;
    edge.id = readString(stream, "edge id");
    edge.type = parseEdgeType(readString(stream, "edge type"));
    edge.sourceKind = parseEndpointKind(readString(stream, "edge sourceKind"));
    edge.sourceId = readString(stream, "edge sourceId");
    edge.targetKind = parseEndpointKind(readString(stream, "edge targetKind"));
    edge.targetId = readString(stream, "edge targetId");
    if (readSize(stream, "edge has orderIndex") != 0) {
        edge.orderIndex = readSize(stream, "edge orderIndex");
    }
    edge.orderPath = readSizeVector(stream, "edge orderPath");
    edge.evidence = readString(stream, "edge evidence");
    return edge;
}

} // namespace

double nextGridBeat(double rawBeat, double gridSize, LoopRange loop) {
    if (gridSize <= 0.0) {
        throw std::invalid_argument("gridSize must be positive");
    }
    if (loop.endBeat <= loop.startBeat) {
        throw std::invalid_argument("loop end must be greater than loop start");
    }

    double relativeBeat = rawBeat;
    while (relativeBeat < loop.startBeat - kBeatEpsilon) {
        relativeBeat += (loop.endBeat - loop.startBeat);
    }
    while (relativeBeat >= loop.endBeat - kBeatEpsilon) {
        relativeBeat -= (loop.endBeat - loop.startBeat);
    }

    double committed = ceilToGrid(relativeBeat, gridSize);
    if (committed >= loop.endBeat - kBeatEpsilon) {
        return loop.startBeat;
    }
    return committed;
}

QuantizedNote quantizeRecordedNote(double rawNoteOnBeat, double rawNoteOffBeat, double gridSize, LoopRange loop) {
    if (rawNoteOffBeat < rawNoteOnBeat) {
        throw std::invalid_argument("raw note off must not precede raw note on");
    }

    double rawDuration = rawNoteOffBeat - rawNoteOnBeat;
    double committedStart = nextGridBeat(rawNoteOnBeat, gridSize, loop);
    double durationSteps = std::max(1.0, std::round(rawDuration / gridSize));
    double committedDuration = durationSteps * gridSize;
    double committedEnd = committedStart + committedDuration;

    return QuantizedNote{
        rawNoteOnBeat,
        rawNoteOffBeat,
        committedStart,
        committedDuration,
        committedEnd,
        committedStart == loop.startBeat && rawNoteOnBeat > loop.startBeat
    };
}

std::vector<QuantizedNote> splitOrWrapAcrossLoop(const QuantizedNote& note, LoopRange loop) {
    if (loop.endBeat <= loop.startBeat) {
        throw std::invalid_argument("loop end must be greater than loop start");
    }
    if (note.committedDurationBeats < 0.0) {
        throw std::invalid_argument("committed duration must not be negative");
    }
    if (note.committedStartBeat >= loop.startBeat - kBeatEpsilon
        && note.committedEndBeat <= loop.endBeat + kBeatEpsilon) {
        return {note};
    }

    std::vector<QuantizedNote> parts;
    double cursor = note.committedStartBeat;
    double remaining = note.committedDurationBeats;
    bool wrapped = note.wrappedToLoopStart;

    while (cursor < loop.startBeat - kBeatEpsilon) {
        cursor += (loop.endBeat - loop.startBeat);
        wrapped = true;
    }
    while (cursor >= loop.endBeat - kBeatEpsilon) {
        cursor -= (loop.endBeat - loop.startBeat);
        wrapped = true;
    }

    while (remaining > kBeatEpsilon) {
        double available = loop.endBeat - cursor;
        if (available <= kBeatEpsilon) {
            cursor = loop.startBeat;
            available = loop.endBeat - loop.startBeat;
            wrapped = true;
        }

        double duration = std::min(remaining, available);
        QuantizedNote segment = note;
        segment.committedStartBeat = cursor;
        segment.committedDurationBeats = duration;
        segment.committedEndBeat = cursor + duration;
        segment.wrappedToLoopStart = wrapped;
        parts.push_back(segment);

        remaining -= duration;
        cursor = loop.startBeat;
        wrapped = true;
    }

    return parts;
}

std::vector<ValidationIssue> validateRelationshipEdge(const RelationshipEdge& edge) {
    std::vector<ValidationIssue> issues;

    if (edge.id.empty()) {
        issues.push_back({"edge id is required"});
    }
    if (edge.sourceId.empty() || edge.targetId.empty()) {
        issues.push_back({"edge source and target ids are required"});
    }

    if (edge.type == EdgeType::Contains) {
        if (!edge.orderIndex.has_value()) {
            issues.push_back({"contains edge must include orderIndex"});
        }
        if (edge.orderPath.empty()) {
            issues.push_back({"contains edge must include orderPath"});
        }
        if (edge.orderIndex.has_value() && !edge.orderPath.empty() && edge.orderPath.back() != *edge.orderIndex) {
            issues.push_back({"contains edge orderPath final component must match orderIndex"});
        }
        if (!canContain(edge.sourceKind, edge.targetKind)) {
            issues.push_back({"contains edge endpoint kinds are not an allowed parent-child relationship"});
        }
    } else {
        if (edge.orderIndex.has_value() || !edge.orderPath.empty()) {
            issues.push_back({"non-contains edge must not define ordering"});
        }
    }

    if (edge.type == EdgeType::Instantiates && !(edge.sourceKind == EndpointKind::PatternInstance && edge.targetKind == EndpointKind::CanonicalPattern)) {
        issues.push_back({"instantiates edge must be pattern_instance -> canonical_pattern"});
    }

    if (edge.type == EdgeType::RepetitionOf
        && !(isPatternLike(edge.sourceKind) && isPatternLike(edge.targetKind))) {
        issues.push_back({"repetition_of edge endpoints must be canonical_pattern or pattern_instance"});
    }

    if ((edge.type == EdgeType::VariationOf || edge.type == EdgeType::SimplificationOf || edge.type == EdgeType::RhythmicVariationOf)
        && !(isPatternLike(edge.sourceKind) && isPatternLike(edge.targetKind))) {
        issues.push_back({"lineage edge endpoints must be canonical_pattern or pattern_instance"});
    }

    if (edge.type == EdgeType::BelongsToFamily && !canBelongToFamily(edge.sourceKind, edge.targetKind)) {
        issues.push_back({"belongs_to_family edge endpoints must be section -> section_family or pattern endpoint -> pattern family/collection"});
    }

    if (edge.type == EdgeType::DerivedFromProposal
        && !((edge.sourceKind == EndpointKind::Note
                || edge.sourceKind == EndpointKind::Clip
                || edge.sourceKind == EndpointKind::PatternInstance
                || edge.sourceKind == EndpointKind::CanonicalPattern)
            && edge.targetKind == EndpointKind::Proposal)) {
        issues.push_back({"derived_from_proposal edge must be note, clip, pattern_instance, or canonical_pattern -> proposal"});
    }

    if (edge.type == EdgeType::ImportedFrom
        && !(canBeImported(edge.sourceKind) && edge.targetKind == EndpointKind::CatalogSource)) {
        issues.push_back({"imported_from edge must link an imported graph endpoint to catalog_source"});
    }

    return issues;
}

std::vector<ValidationIssue> validateSiblingOrder(const std::vector<RelationshipEdge>& edges, const std::string& parentId) {
    std::vector<ValidationIssue> issues;
    std::map<std::size_t, std::string> seen;

    for (const auto& edge : edges) {
        if (edge.type != EdgeType::Contains || edge.sourceId != parentId) {
            continue;
        }

        auto edgeIssues = validateRelationshipEdge(edge);
        issues.insert(issues.end(), edgeIssues.begin(), edgeIssues.end());
        if (!edge.orderIndex.has_value()) {
            continue;
        }

        auto [_, inserted] = seen.emplace(*edge.orderIndex, edge.id);
        if (!inserted) {
            std::ostringstream message;
            message << "duplicate orderIndex " << *edge.orderIndex << " under parent " << parentId;
            issues.push_back({message.str()});
        }
    }

    return issues;
}

std::vector<ValidationIssue> validateSectionRanges(const std::vector<SectionRange>& sections) {
    std::vector<ValidationIssue> issues;

    for (const auto& section : sections) {
        if (section.id.empty()) {
            issues.push_back({"section id is required"});
        }
        if (section.endBeat <= section.startBeat) {
            issues.push_back({"section endBeat must be greater than startBeat"});
        }
    }

    for (std::size_t i = 0; i < sections.size(); ++i) {
        for (std::size_t j = i + 1; j < sections.size(); ++j) {
            bool overlaps = sections[i].startBeat < sections[j].endBeat
                && sections[j].startBeat < sections[i].endBeat;
            if (overlaps) {
                issues.push_back({"section ranges must not overlap"});
            }
        }
    }

    return issues;
}

AcceptedProposal acceptProposal(const Proposal& proposal) {
    AcceptedProposal accepted;
    accepted.proposalId = proposal.id;

    for (std::size_t index = 0; index < proposal.notes.size(); ++index) {
        NoteEvent note = proposal.notes[index];
        note.source = "accepted_proposal";
        note.provenanceIds.push_back(proposal.id);
        if (note.id.empty()) {
            note.id = proposal.id + ":note:" + std::to_string(index);
        }
        accepted.committedNotes.push_back(note);
    }

    return accepted;
}

ProjectState createCheckpointProject() {
    ProjectState project;
    project.metadata = {"musicgraph-project/v1", "project:checkpoint", "MusicGraphDAW Checkpoint"};
    project.completeSongId = "song-root:checkpoint";
    ensureDefaultTiming(project);
    project.catalogSources.push_back({"catalog:heuristic_exports", "heuristic_exports/index.json", "heuristic-song-export/v3"});
    project.patternCollections.push_back({"collection:mmx:bass", "MMX bass motifs"});
    project.sectionFamilies.push_back({"section-family:main-theme", "Main theme sections", "main_theme", "new"});
    project.variationFamilies.push_back({"variation-family:bass:a", "Bass A variations", "motif_variation"});
    project.callResponseGroups.push_back({"call-response:checkpoint:a", "Checkpoint call response"});
    project.sections.push_back({"section:a", "Part A", "main_theme", {0.0, 4.0}});
    project.subsectionSkeletons.push_back({"skeleton:a:loop", "section:a", "loop"});
    project.tracks.push_back({"track:bass", "section:a", "bass", "instrument:builtin:sine"});
    project.sectionAssetManifests.push_back({"section:a", {{"track:bass", "bass", "bass", true}}});
    project.clips.push_back({"clip:bass:a", "section:a", "track:bass", {}});
    project.canonicalPatterns.push_back({"pattern:bass:a", "Checkpoint bass cell", "bass", "catalog:heuristic_exports"});
    project.patternInstances.push_back({"pattern-instance:bass:a:1", "pattern:bass:a", MaterialRole::CanonicalReuse, {0, 0, 0, 1}});
    project.patternInstances.push_back({"pattern-instance:bass:a:repeat", "pattern:bass:a", MaterialRole::Repetition, {0, 0, 0, 2}});
    project.patternInstances.push_back({"pattern-instance:bass:a:variation", "pattern:bass:a", MaterialRole::Variation, {0, 0, 0, 3}});
    project.patternInstances.push_back({"pattern-instance:bass:a:rhythmic", "pattern:bass:a", MaterialRole::RhythmicVariation, {0, 0, 0, 4}});
    project.patternInstances.push_back({"pattern-instance:bass:a:simplified", "pattern:bass:a", MaterialRole::Simplification, {0, 0, 0, 5}});
    project.relationships.push_back({
        "edge:contains:root:a",
        EdgeType::Contains,
        EndpointKind::CompleteSong,
        project.completeSongId,
        EndpointKind::Section,
        "section:a",
        0,
        {0},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:contains:section:a:skeleton",
        EdgeType::Contains,
        EndpointKind::Section,
        "section:a",
        EndpointKind::SubsectionSkeleton,
        "skeleton:a:loop",
        0,
        {0, 0},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:contains:skeleton:a:bass",
        EdgeType::Contains,
        EndpointKind::SubsectionSkeleton,
        "skeleton:a:loop",
        EndpointKind::InstrumentRole,
        "track:bass",
        0,
        {0, 0, 0},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:contains:track:bass:clip",
        EdgeType::Contains,
        EndpointKind::InstrumentRole,
        "track:bass",
        EndpointKind::Clip,
        "clip:bass:a",
        0,
        {0, 0, 0, 0},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:contains:track:bass:pattern-instance",
        EdgeType::Contains,
        EndpointKind::InstrumentRole,
        "track:bass",
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:1",
        1,
        {0, 0, 0, 1},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:instantiates:bass:a:1",
        EdgeType::Instantiates,
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:1",
        EndpointKind::CanonicalPattern,
        "pattern:bass:a",
        std::nullopt,
        {},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:contains:track:bass:pattern-instance:repeat",
        EdgeType::Contains,
        EndpointKind::InstrumentRole,
        "track:bass",
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:repeat",
        2,
        {0, 0, 0, 2},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:contains:track:bass:pattern-instance:variation",
        EdgeType::Contains,
        EndpointKind::InstrumentRole,
        "track:bass",
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:variation",
        3,
        {0, 0, 0, 3},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:contains:track:bass:pattern-instance:rhythmic",
        EdgeType::Contains,
        EndpointKind::InstrumentRole,
        "track:bass",
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:rhythmic",
        4,
        {0, 0, 0, 4},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:contains:track:bass:pattern-instance:simplified",
        EdgeType::Contains,
        EndpointKind::InstrumentRole,
        "track:bass",
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:simplified",
        5,
        {0, 0, 0, 5},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:instantiates:bass:a:repeat",
        EdgeType::Instantiates,
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:repeat",
        EndpointKind::CanonicalPattern,
        "pattern:bass:a",
        std::nullopt,
        {},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:instantiates:bass:a:variation",
        EdgeType::Instantiates,
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:variation",
        EndpointKind::CanonicalPattern,
        "pattern:bass:a",
        std::nullopt,
        {},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:instantiates:bass:a:rhythmic",
        EdgeType::Instantiates,
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:rhythmic",
        EndpointKind::CanonicalPattern,
        "pattern:bass:a",
        std::nullopt,
        {},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:instantiates:bass:a:simplified",
        EdgeType::Instantiates,
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:simplified",
        EndpointKind::CanonicalPattern,
        "pattern:bass:a",
        std::nullopt,
        {},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:repetition:bass:a:repeat",
        EdgeType::RepetitionOf,
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:repeat",
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:1",
        std::nullopt,
        {},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:variation:bass:a:variation",
        EdgeType::VariationOf,
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:variation",
        EndpointKind::CanonicalPattern,
        "pattern:bass:a",
        std::nullopt,
        {},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:rhythmic-variation:bass:a:rhythmic",
        EdgeType::RhythmicVariationOf,
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:rhythmic",
        EndpointKind::CanonicalPattern,
        "pattern:bass:a",
        std::nullopt,
        {},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:simplification:bass:a:simplified",
        EdgeType::SimplificationOf,
        EndpointKind::PatternInstance,
        "pattern-instance:bass:a:simplified",
        EndpointKind::CanonicalPattern,
        "pattern:bass:a",
        std::nullopt,
        {},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:section-family:a",
        EdgeType::BelongsToFamily,
        EndpointKind::Section,
        "section:a",
        EndpointKind::SectionFamily,
        "section-family:main-theme",
        std::nullopt,
        {},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:variation-family:bass:a",
        EdgeType::BelongsToFamily,
        EndpointKind::CanonicalPattern,
        "pattern:bass:a",
        EndpointKind::VariationFamily,
        "variation-family:bass:a",
        std::nullopt,
        {},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:call-response:skeleton:a",
        EdgeType::BelongsToFamily,
        EndpointKind::SubsectionSkeleton,
        "skeleton:a:loop",
        EndpointKind::CallResponseGroup,
        "call-response:checkpoint:a",
        std::nullopt,
        {},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:collection:bass:a",
        EdgeType::BelongsToFamily,
        EndpointKind::CanonicalPattern,
        "pattern:bass:a",
        EndpointKind::PatternCollection,
        "collection:mmx:bass",
        std::nullopt,
        {},
        "checkpoint_fixture"
    });
    project.relationships.push_back({
        "edge:imported:pattern:bass:a",
        EdgeType::ImportedFrom,
        EndpointKind::CanonicalPattern,
        "pattern:bass:a",
        EndpointKind::CatalogSource,
        "catalog:heuristic_exports",
        std::nullopt,
        {},
        "checkpoint_fixture"
    });
    project.commandLog.push_back({"command:1", "create_checkpoint_project", "Created one-section validation project"});
    return project;
}

std::vector<ValidationIssue> validateProjectState(const ProjectState& project) {
    std::vector<ValidationIssue> issues;

    if (project.metadata.schemaVersion != "musicgraph-project/v1") {
        issues.push_back({"project schemaVersion must be musicgraph-project/v1"});
    }
    if (project.metadata.projectId.empty()) {
        issues.push_back({"project id is required"});
    }
    if (project.completeSongId.empty()) {
        issues.push_back({"complete_song root id is required"});
    }
    if (project.tempoMap.empty()) {
        issues.push_back({"tempo map must contain at least one entry"});
    }
    for (const auto& tempo : project.tempoMap) {
        if (!std::isfinite(tempo.beat) || tempo.beat < 0.0 || !std::isfinite(tempo.bpm) || tempo.bpm <= 0.0) {
            issues.push_back({"tempo map entries must have non-negative beat and positive bpm"});
        }
    }
    if (project.timeSignatureMap.empty()) {
        issues.push_back({"time signature map must contain at least one entry"});
    }
    for (const auto& signature : project.timeSignatureMap) {
        const bool denominatorPowerOfTwo = signature.denominator > 0 && (signature.denominator & (signature.denominator - 1)) == 0;
        if (!std::isfinite(signature.beat) || signature.beat < 0.0 || signature.numerator <= 0 || signature.numerator > 255 || !denominatorPowerOfTwo) {
            issues.push_back({"time signature entries must have non-negative beat, 1..255 numerator, and power-of-two denominator"});
        }
    }
    if (project.keyMap.empty()) {
        issues.push_back({"key map must contain at least one entry"});
    }
    for (const auto& key : project.keyMap) {
        if (!std::isfinite(key.beat) || key.beat < 0.0 || key.root.empty() || key.mode.empty()) {
            issues.push_back({"key map entries must have non-negative beat, root, and mode"});
        }
    }

    for (const auto& section : project.sections) {
        if (section.id.empty()) {
            issues.push_back({"section id is required"});
        }
        if (!std::isfinite(section.loop.startBeat) || !std::isfinite(section.loop.endBeat) || section.loop.endBeat <= section.loop.startBeat) {
            issues.push_back({"section range must have finite startBeat and endBeat with endBeat > startBeat"});
        }
    }

    std::set<std::string> rootedSectionIds;
    for (const auto& edge : project.relationships) {
        auto edgeIssues = validateRelationshipEdge(edge);
        issues.insert(issues.end(), edgeIssues.begin(), edgeIssues.end());
        auto sourceExists = endpointExists(project, edge.sourceKind, edge.sourceId);
        auto targetExists = endpointExists(project, edge.targetKind, edge.targetId);
        if (!edge.sourceId.empty() && sourceExists.has_value() && !*sourceExists) {
            issues.push_back({"relationship source endpoint does not exist in project"});
        }
        if (!edge.targetId.empty() && targetExists.has_value() && !*targetExists) {
            issues.push_back({"relationship target endpoint does not exist in project"});
        }
        if (edge.type == EdgeType::Contains
            && edge.sourceKind == EndpointKind::CompleteSong
            && edge.sourceId == project.completeSongId
            && edge.targetKind == EndpointKind::Section
            && findSection(project, edge.targetId) != nullptr) {
            rootedSectionIds.insert(edge.targetId);
        }
        if (edge.type == EdgeType::Contains && edge.orderIndex.has_value()) {
            std::vector<std::size_t> expectedPath;
            bool shouldCheckPath = false;
            if (edge.sourceKind == EndpointKind::CompleteSong && edge.sourceId == project.completeSongId) {
                expectedPath = {*edge.orderIndex};
                shouldCheckPath = true;
            } else if (auto sourcePath = parentOrderPath(project, edge.sourceKind, edge.sourceId)) {
                expectedPath = *sourcePath;
                expectedPath.push_back(*edge.orderIndex);
                shouldCheckPath = true;
            } else if (sourceExists.value_or(false)) {
                issues.push_back({"contains edge source must be reachable from complete_song"});
            }
            if (shouldCheckPath && edge.orderPath != expectedPath) {
                issues.push_back({"contains edge orderPath must extend the parent orderPath"});
            }
        }
    }
    if (rootedSectionIds.empty()) {
        issues.push_back({"complete_song root must contain at least one section"});
    }
    for (const auto& source : project.catalogSources) {
        if (source.id.empty()) {
            issues.push_back({"catalog source id is required"});
        }
    }
    for (const auto& collection : project.patternCollections) {
        if (collection.id.empty()) {
            issues.push_back({"pattern collection id is required"});
        }
    }
    for (const auto& family : project.sectionFamilies) {
        if (family.id.empty()) {
            issues.push_back({"section family id is required"});
        }
    }
    for (const auto& family : project.variationFamilies) {
        if (family.id.empty()) {
            issues.push_back({"variation family id is required"});
        }
    }
    for (const auto& group : project.callResponseGroups) {
        if (group.id.empty()) {
            issues.push_back({"call response group id is required"});
        }
    }
    for (const auto& section : project.sections) {
        if (!rootedSectionIds.contains(section.id)) {
            issues.push_back({"section must be reachable through a complete_song contains edge"});
        }
    }

    for (const auto& skeleton : project.subsectionSkeletons) {
        if (skeleton.id.empty()) {
            issues.push_back({"subsection skeleton id is required"});
        }
        if (!findSection(project, skeleton.sectionId)) {
            issues.push_back({"subsection skeleton references missing section"});
        } else if (!hasContainsEdge(project, EndpointKind::Section, skeleton.sectionId, EndpointKind::SubsectionSkeleton, skeleton.id)) {
            issues.push_back({"subsection skeleton must be reachable through a section contains edge"});
        }
    }

    std::set<std::string> containsParents;
    for (const auto& edge : project.relationships) {
        if (edge.type == EdgeType::Contains) {
            containsParents.insert(edge.sourceId);
        }
    }
    for (const auto& parentId : containsParents) {
        auto siblingIssues = validateSiblingOrder(project.relationships, parentId);
        issues.insert(issues.end(), siblingIssues.begin(), siblingIssues.end());
    }

    for (const auto& track : project.tracks) {
        if (!findSection(project, track.sectionId)) {
            issues.push_back({"track references missing section"});
        } else if (!hasContainsEdge(project, EndpointKind::Section, track.sectionId, EndpointKind::InstrumentRole, track.id)
            && !std::any_of(project.subsectionSkeletons.begin(), project.subsectionSkeletons.end(), [&](const SubsectionSkeleton& skeleton) {
                return skeleton.sectionId == track.sectionId
                    && hasContainsEdge(project, EndpointKind::SubsectionSkeleton, skeleton.id, EndpointKind::InstrumentRole, track.id);
            })) {
            issues.push_back({"track must be reachable through a section or subsection contains edge"});
        }
    }

    std::set<std::string> manifestSectionIds;
    for (const auto& manifest : project.sectionAssetManifests) {
        if (!findSection(project, manifest.sectionId)) {
            issues.push_back({"section asset manifest references missing section"});
        } else if (!manifestSectionIds.insert(manifest.sectionId).second) {
            issues.push_back({"section has duplicate asset manifests"});
        }
        if (manifest.roleAssets.empty()) {
            issues.push_back({"section asset manifest must contain at least one role asset"});
        }
        std::set<std::string> manifestTrackIds;
        for (const auto& asset : manifest.roleAssets) {
            if (!hasNonWhitespace(asset.trackId)) {
                issues.push_back({"section asset role track id is required"});
                continue;
            }
            const auto* track = findTrack(project, asset.trackId);
            if (!track) {
                issues.push_back({"section asset role references missing track"});
                continue;
            }
            if (track->sectionId != manifest.sectionId) {
                issues.push_back({"section asset role track must belong to the manifest section"});
            }
            if (!manifestTrackIds.insert(asset.trackId).second) {
                issues.push_back({"section asset manifest contains duplicate role track"});
            }
            if (!hasNonWhitespace(asset.role)) {
                issues.push_back({"section asset role is required"});
            }
            if (!hasNonWhitespace(asset.label)) {
                issues.push_back({"section asset label is required"});
            }
        }
    }

    for (const auto& pattern : project.canonicalPatterns) {
        if (pattern.id.empty()) {
            issues.push_back({"canonical pattern id is required"});
        }
        if (!pattern.sourceCatalogId.empty()) {
            if (!hasCatalogSource(project, pattern.sourceCatalogId)) {
                issues.push_back({"canonical pattern references missing catalog source"});
            }
            bool hasImportEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
                return edge.type == EdgeType::ImportedFrom
                    && edge.sourceKind == EndpointKind::CanonicalPattern
                    && edge.sourceId == pattern.id
                    && edge.targetKind == EndpointKind::CatalogSource
                    && edge.targetId == pattern.sourceCatalogId;
            });
            if (!hasImportEdge) {
                issues.push_back({"canonical pattern source provenance must use an imported_from edge"});
            }
        }
    }

    for (const auto& instance : project.patternInstances) {
        if (instance.id.empty()) {
            issues.push_back({"pattern instance id is required"});
        }
        if (!hasCanonicalPattern(project, instance.canonicalPatternId)) {
            issues.push_back({"pattern instance references missing canonical pattern"});
        }
        bool hasInstantiation = std::any_of(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
            return edge.type == EdgeType::Instantiates
                && edge.sourceKind == EndpointKind::PatternInstance
                && edge.sourceId == instance.id
                && edge.targetKind == EndpointKind::CanonicalPattern
                && edge.targetId == instance.canonicalPatternId;
        });
        if (!hasInstantiation) {
            issues.push_back({"pattern instance must instantiate its canonical pattern"});
        }
        auto containment = std::find_if(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
            return edge.type == EdgeType::Contains
                && edge.targetKind == EndpointKind::PatternInstance
                && edge.targetId == instance.id;
        });
        if (containment == project.relationships.end()) {
            issues.push_back({"pattern instance must be reachable through a contains edge"});
        } else if (containment->orderPath != instance.orderPath) {
            issues.push_back({"pattern instance orderPath must match its contains edge"});
        }
    }

    std::set<std::string> projectNoteIds;
    for (const auto& clip : project.clips) {
        if (!findSection(project, clip.sectionId)) {
            issues.push_back({"clip references missing section"});
        }
        const InstrumentRoleTrack* track = findTrack(project, clip.trackId);
        if (!track) {
            issues.push_back({"clip references missing track"});
        } else if (track->sectionId != clip.sectionId) {
            issues.push_back({"clip section must match track section"});
        } else if (!hasContainsEdge(project, EndpointKind::InstrumentRole, clip.trackId, EndpointKind::Clip, clip.id)) {
            issues.push_back({"clip must be reachable through a track contains edge"});
        }
        std::set<std::string> clipNoteIds;
        auto validateClipNote = [&](const NoteEvent& note) {
            if (note.id.empty()) {
                issues.push_back({"note id is required"});
            } else {
                if (!clipNoteIds.insert(note.id).second) {
                    issues.push_back({"clip contains duplicate note id"});
                }
                if (!projectNoteIds.insert(note.id).second) {
                    issues.push_back({"project contains duplicate note id"});
                }
                if (!hasContainsEdge(project, EndpointKind::Clip, clip.id, EndpointKind::Note, note.id)) {
                    issues.push_back({"note must be reachable through a clip contains edge"});
                }
            }
            if (note.pitch < 0 || note.pitch > 127) {
                issues.push_back({"note pitch must be 0..127"});
            }
            if (note.velocity < 1 || note.velocity > 127) {
                issues.push_back({"note velocity must be 1..127"});
            }
            if (note.durationBeats <= 0.0) {
                issues.push_back({"note duration must be positive"});
            }
            for (const auto& rawEventId : note.rawPerformanceEventIds) {
                if (!hasRawPerformanceEvent(project, rawEventId)) {
                    issues.push_back({"note references missing raw performance event"});
                }
            }
        };
        for (const auto& note : clip.notes) {
            validateClipNote(note);
        }
        std::set<std::string> takeLaneIds;
        int activeTakeLanes = 0;
        for (const auto& takeLane : clip.takeLanes) {
            if (takeLane.id.empty()) {
                issues.push_back({"take lane id is required"});
            } else if (!takeLaneIds.insert(takeLane.id).second) {
                issues.push_back({"clip contains duplicate take lane id"});
            }
            if (takeLane.active) {
                ++activeTakeLanes;
            }
            for (const auto& note : takeLane.notes) {
                validateClipNote(note);
            }
        }
        if (activeTakeLanes > 1) {
            issues.push_back({"clip can have only one active take lane"});
        }
    }

    std::set<std::string> proposalIds;
    for (const auto& proposal : project.proposals) {
        if (proposal.id.empty()) {
            issues.push_back({"proposal id is required"});
        } else if (!proposalIds.insert(proposal.id).second) {
            issues.push_back({"project contains duplicate proposal id"});
        }
        if (proposal.notes.empty()) {
            issues.push_back({"proposal notes cannot be empty"});
            continue;
        }

        Proposal validationProposal = proposal;
        validationProposal.status = ProposalStatus::Pending;
        try {
            validatePendingProposalImport(
                project,
                validationProposal,
                validationProposal.sectionId,
                validationProposal.trackId,
                validationProposal.instrumentRole);
        } catch (const std::invalid_argument& error) {
            const std::string proposalId = proposal.id.empty() ? std::string("<missing>") : proposal.id;
            issues.push_back({"proposal " + proposalId + " is invalid: " + error.what()});
        }
    }

    return issues;
}

ProjectGraphInspection inspectProjectGraph(const ProjectState& project, const std::string& sectionId, const std::string& trackId) {
    ProjectGraphInspection inspection;
    inspection.sectionCount = static_cast<int>(project.sections.size());
    inspection.subsectionSkeletonCount = static_cast<int>(project.subsectionSkeletons.size());
    inspection.trackCount = static_cast<int>(project.tracks.size());
    inspection.clipCount = static_cast<int>(project.clips.size());
    inspection.canonicalPatternCount = static_cast<int>(project.canonicalPatterns.size());
    inspection.patternInstanceCount = static_cast<int>(project.patternInstances.size());
    inspection.patternCollectionCount = static_cast<int>(project.patternCollections.size());
    inspection.sectionFamilyCount = static_cast<int>(project.sectionFamilies.size());
    inspection.variationFamilyCount = static_cast<int>(project.variationFamilies.size());
    inspection.callResponseGroupCount = static_cast<int>(project.callResponseGroups.size());
    inspection.proposalCount = static_cast<int>(project.proposals.size());
    inspection.currentSectionId = sectionId;
    inspection.currentTrackId = trackId;

    std::map<std::size_t, std::string> rootOrderToSectionId;
    for (const auto& edge : project.relationships) {
        switch (edge.type) {
        case EdgeType::Contains:
            ++inspection.containsEdgeCount;
            if (edge.sourceKind == EndpointKind::CompleteSong
                && edge.sourceId == project.completeSongId
                && edge.targetKind == EndpointKind::Section
                && edge.orderIndex.has_value()) {
                rootOrderToSectionId[*edge.orderIndex] = edge.targetId;
            }
            break;
        case EdgeType::RepetitionOf:
            ++inspection.repetitionEdgeCount;
            break;
        case EdgeType::VariationOf:
            ++inspection.variationEdgeCount;
            break;
        case EdgeType::RhythmicVariationOf:
            ++inspection.rhythmicVariationEdgeCount;
            break;
        case EdgeType::SimplificationOf:
            ++inspection.simplificationEdgeCount;
            break;
        case EdgeType::ImportedFrom:
            ++inspection.importedFromEdgeCount;
            break;
        case EdgeType::DerivedFromProposal:
            ++inspection.proposalProvenanceEdgeCount;
            break;
        default:
            break;
        }
    }

    for (const auto& clip : project.clips) {
        inspection.noteCount += static_cast<int>(clip.notes.size());
        for (const auto& takeLane : clip.takeLanes) {
            inspection.noteCount += static_cast<int>(takeLane.notes.size());
        }
        if (clip.sectionId == sectionId) {
            ++inspection.currentSectionClipCount;
            inspection.currentSectionNoteCount += static_cast<int>(clip.notes.size());
            for (const auto& takeLane : clip.takeLanes) {
                inspection.currentSectionNoteCount += static_cast<int>(takeLane.notes.size());
            }
        }
        if (clip.trackId == trackId) {
            inspection.currentTrackNoteCount += static_cast<int>(clip.notes.size());
            for (const auto& takeLane : clip.takeLanes) {
                inspection.currentTrackNoteCount += static_cast<int>(takeLane.notes.size());
            }
        }
    }

    if (const Section* section = findSection(project, sectionId)) {
        inspection.currentSectionName = section->name;
        inspection.currentSectionPurpose = section->purpose;
        inspection.currentSectionLoopPolicy = section->loopPolicy;
    }
    for (const auto& edge : project.relationships) {
        if (edge.type == EdgeType::BelongsToFamily
                && edge.sourceKind == EndpointKind::Section
                && edge.sourceId == sectionId
                && edge.targetKind == EndpointKind::SectionFamily) {
            inspection.currentSectionFamilyId = edge.targetId;
            if (const auto* family = findSectionFamily(project, edge.targetId)) {
                inspection.currentSectionFamilyName = family->name;
                inspection.currentSectionFamilyMode = family->mode;
            }
            break;
        }
    }
    if (const SectionAssetManifest* manifest = findSectionAssetManifest(project, sectionId)) {
        inspection.currentSectionAssetCount = static_cast<int>(manifest->roleAssets.size());
    }
    if (const InstrumentRoleTrack* track = findTrack(project, trackId)) {
        inspection.currentTrackRole = track->role;
    }

    for (const auto& skeleton : project.subsectionSkeletons) {
        if (skeleton.sectionId == sectionId) {
            ++inspection.currentSectionSkeletonCount;
        }
    }
    for (const auto& edge : project.relationships) {
        if (edge.type == EdgeType::Contains
            && edge.sourceKind == EndpointKind::SubsectionSkeleton
            && edge.targetKind == EndpointKind::InstrumentRole
            && edge.targetId == trackId) {
            inspection.currentTrackSubsectionSkeletonId = edge.sourceId;
            auto skeleton = std::find_if(project.subsectionSkeletons.begin(), project.subsectionSkeletons.end(), [&](const SubsectionSkeleton& candidate) {
                return candidate.id == edge.sourceId;
            });
            if (skeleton != project.subsectionSkeletons.end()) {
                inspection.currentTrackSubsectionSkeletonFunction = skeleton->function;
            }
            break;
        }
    }
    if (!inspection.currentTrackSubsectionSkeletonId.empty()) {
        std::set<std::string> addedCallResponseGroupIds;
        for (const auto& edge : project.relationships) {
            if (edge.type == EdgeType::BelongsToFamily
                    && edge.sourceKind == EndpointKind::SubsectionSkeleton
                    && edge.sourceId == inspection.currentTrackSubsectionSkeletonId
                    && edge.targetKind == EndpointKind::CallResponseGroup
                    && addedCallResponseGroupIds.insert(edge.targetId).second) {
                CallResponseGroupSummary summary;
                summary.id = edge.targetId;
                if (const auto* group = findCallResponseGroup(project, edge.targetId)) {
                    summary.name = group->name;
                }
                inspection.currentTrackCallResponseGroups.push_back(std::move(summary));
            }
        }
        std::sort(inspection.currentTrackCallResponseGroups.begin(), inspection.currentTrackCallResponseGroups.end(), [](const auto& left, const auto& right) {
            return left.id < right.id;
        });
    }
    for (const auto& track : project.tracks) {
        if (track.sectionId == sectionId) {
            ++inspection.currentSectionTrackCount;
        }
    }

    std::map<std::string, std::string> instanceToCanonical;
    for (const auto& instance : project.patternInstances) {
        instanceToCanonical[instance.id] = instance.canonicalPatternId;
        if (!instance.orderPath.empty()) {
            auto found = rootOrderToSectionId.find(instance.orderPath.front());
            if (found != rootOrderToSectionId.end() && found->second == sectionId) {
                ++inspection.currentSectionPatternInstanceCount;
            }
        }
    }

    for (const auto& edge : project.relationships) {
        if (edge.type == EdgeType::Contains
            && edge.sourceKind == EndpointKind::InstrumentRole
            && edge.sourceId == trackId
            && edge.targetKind == EndpointKind::PatternInstance) {
            ++inspection.currentTrackPatternInstanceCount;
            auto found = instanceToCanonical.find(edge.targetId);
            if (found != instanceToCanonical.end()) {
                inspection.currentTrackCanonicalPatternIds.push_back(found->second);
            }
        }
    }
    std::sort(inspection.currentTrackCanonicalPatternIds.begin(), inspection.currentTrackCanonicalPatternIds.end());
    inspection.currentTrackCanonicalPatternIds.erase(
        std::unique(inspection.currentTrackCanonicalPatternIds.begin(), inspection.currentTrackCanonicalPatternIds.end()),
        inspection.currentTrackCanonicalPatternIds.end());

    std::set<std::string> currentPatternIds(inspection.currentTrackCanonicalPatternIds.begin(), inspection.currentTrackCanonicalPatternIds.end());
    std::set<std::string> addedVariationFamilyIds;
    for (const auto& edge : project.relationships) {
        if (edge.type == EdgeType::BelongsToFamily
                && edge.sourceKind == EndpointKind::CanonicalPattern
                && currentPatternIds.contains(edge.sourceId)
                && edge.targetKind == EndpointKind::VariationFamily
                && addedVariationFamilyIds.insert(edge.targetId).second) {
            VariationFamilySummary summary;
            summary.id = edge.targetId;
            if (const auto* family = findVariationFamily(project, edge.targetId)) {
                summary.name = family->name;
                summary.variationType = family->variationType;
            }
            inspection.currentTrackVariationFamilies.push_back(std::move(summary));
        }
    }
    std::sort(inspection.currentTrackVariationFamilies.begin(), inspection.currentTrackVariationFamilies.end(), [](const auto& left, const auto& right) {
        return left.id < right.id;
    });

    std::set<std::string> addedPatternCollectionIds;
    for (const auto& edge : project.relationships) {
        if (edge.type == EdgeType::BelongsToFamily
                && edge.sourceKind == EndpointKind::CanonicalPattern
                && currentPatternIds.contains(edge.sourceId)
                && edge.targetKind == EndpointKind::PatternCollection
                && addedPatternCollectionIds.insert(edge.targetId).second) {
            PatternCollectionSummary summary;
            summary.id = edge.targetId;
            if (const auto* collection = findPatternCollection(project, edge.targetId)) {
                summary.name = collection->name;
            }
            inspection.currentTrackPatternCollections.push_back(std::move(summary));
        }
    }
    std::sort(inspection.currentTrackPatternCollections.begin(), inspection.currentTrackPatternCollections.end(), [](const auto& left, const auto& right) {
        return left.id < right.id;
    });

    return inspection;
}

void addSectionToProject(ProjectState& project, const Section& section) {
    if (section.id.empty()) {
        throw std::invalid_argument("section id is required");
    }
    if (findSection(project, section.id)) {
        throw std::invalid_argument("section id already exists");
    }
    if (section.loop.endBeat <= section.loop.startBeat) {
        throw std::invalid_argument("section loop end must be greater than start");
    }
    if (sectionLoopOverlapsOtherSection(project, section.id, section.loop)) {
        throw std::invalid_argument("section loop overlaps existing section");
    }
    if (!hasNonWhitespace(section.loopPolicy)) {
        throw std::invalid_argument("section loop policy is required");
    }

    std::size_t orderIndex = nextRootSectionIndex(project);
    project.sections.push_back(section);
    project.relationships.push_back({
        "edge:contains:root:" + section.id,
        EdgeType::Contains,
        EndpointKind::CompleteSong,
        project.completeSongId,
        EndpointKind::Section,
        section.id,
        orderIndex,
        {orderIndex},
        "user_action"
    });
    project.commandLog.push_back({
        nextCommandId(project),
        "add_section",
        "Added section " + section.id
    });
}

Section duplicateSectionAsVariation(ProjectState& project, const std::string& sourceSectionId, const Section& section) {
    const Section* sourceSectionPtr = findSection(project, sourceSectionId);
    if (!sourceSectionPtr) {
        throw std::invalid_argument("source section not found");
    }
    const Section sourceSection = *sourceSectionPtr;
    if (section.id == sourceSectionId) {
        throw std::invalid_argument("variation section id must differ from source section id");
    }

    const double beatOffset = section.loop.startBeat - sourceSection.loop.startBeat;
    addSectionToProject(project, section);

    const std::string familyId = "section-family:" + sourceSectionId + ":variations";
    if (!hasSectionFamily(project, familyId)) {
        project.sectionFamilies.push_back({
            familyId,
            sourceSection.name + " variations",
            sourceSection.purpose,
            "variation"
        });
    }

    auto addFamilyEdge = [&](const std::string& memberSectionId) {
        const std::string edgeId = "edge:section-family:" + memberSectionId + ":" + familyId;
        if (!hasRelationshipId(project, edgeId)) {
            project.relationships.push_back({
                edgeId,
                EdgeType::BelongsToFamily,
                EndpointKind::Section,
                memberSectionId,
                EndpointKind::SectionFamily,
                familyId,
                std::nullopt,
                {},
                "section_variation"
            });
        }
    };
    addFamilyEdge(sourceSectionId);
    addFamilyEdge(section.id);

    std::vector<SubsectionSkeleton> sourceSkeletons;
    for (const auto& skeleton : project.subsectionSkeletons) {
        if (skeleton.sectionId == sourceSectionId) {
            sourceSkeletons.push_back(skeleton);
        }
    }

    for (const auto& sourceSkeleton : sourceSkeletons) {
        std::vector<std::string> sourceTrackIds;
        for (const auto& edge : project.relationships) {
            if (edge.type == EdgeType::Contains
                    && edge.sourceKind == EndpointKind::SubsectionSkeleton
                    && edge.sourceId == sourceSkeleton.id
                    && edge.targetKind == EndpointKind::InstrumentRole) {
                sourceTrackIds.push_back(edge.targetId);
            }
        }
        std::sort(sourceTrackIds.begin(), sourceTrackIds.end());
        sourceTrackIds.erase(std::unique(sourceTrackIds.begin(), sourceTrackIds.end()), sourceTrackIds.end());

        for (const auto& sourceTrackId : sourceTrackIds) {
            const InstrumentRoleTrack* sourceTrackPtr = findTrack(project, sourceTrackId);
            if (!sourceTrackPtr) {
                continue;
            }
            const InstrumentRoleTrack sourceTrack = *sourceTrackPtr;
            const std::string skeletonId = sourceSkeleton.id + ":variation:" + section.id + ":" + sourceTrack.id;
            const std::string trackId = sourceTrack.id + ":variation:" + section.id;
            const std::string clipId = "clip:" + trackId;
            addRoleTrackToSection(
                project,
                section.id,
                skeletonId,
                sourceSkeleton.function,
                {trackId, section.id, sourceTrack.role, sourceTrack.instrumentSlotId},
                {clipId, section.id, trackId, {}});

            Clip* variationClip = findClipById(project, clipId);
            if (!variationClip) {
                throw std::runtime_error("variation clip was not created");
            }

            std::vector<NoteEvent> sourceNotes;
            for (const auto& clip : project.clips) {
                if (clip.trackId == sourceTrack.id) {
                    sourceNotes.insert(sourceNotes.end(), clip.notes.begin(), clip.notes.end());
                }
            }
            std::sort(sourceNotes.begin(), sourceNotes.end(), [](const NoteEvent& left, const NoteEvent& right) {
                if (left.startBeat != right.startBeat) {
                    return left.startBeat < right.startBeat;
                }
                return left.pitch < right.pitch;
            });

            for (const auto& sourceNote : sourceNotes) {
                NoteEvent note = sourceNote;
                note.id = sourceNote.id + ":variation:" + section.id;
                if (hasNote(project, note.id)) {
                    throw std::invalid_argument("generated variation note id already exists");
                }
                note.startBeat += beatOffset;
                note.source = "section_variation";
                note.provenanceIds.push_back(sourceNote.id);
                note.rawPerformanceEventIds.clear();
                const std::size_t orderIndex = nextContainsChildIndex(project, EndpointKind::Clip, variationClip->id);
                variationClip->notes.push_back(note);
                project.relationships.push_back({
                    "edge:contains:" + variationClip->id + ":" + note.id,
                    EdgeType::Contains,
                    EndpointKind::Clip,
                    variationClip->id,
                    EndpointKind::Note,
                    note.id,
                    orderIndex,
                    childOrderPath(project, variationClip->id, orderIndex),
                    "section_variation"
                });
            }

            if (!variationClip->notes.empty()) {
                const std::string canonicalPatternId = "pattern:section-source:" + sourceTrack.id;
                if (!hasCanonicalPattern(project, canonicalPatternId)) {
                    project.canonicalPatterns.push_back({
                        canonicalPatternId,
                        sourceSection.name + " " + sourceTrack.role + " source",
                        sourceTrack.role,
                        ""
                    });
                }

                const std::string patternInstanceId = "pattern-instance:section-variation:" + trackId;
                const std::size_t instanceOrderIndex = nextContainsChildIndex(project, EndpointKind::InstrumentRole, trackId);
                const auto instanceOrderPath = childOrderPath(project, trackId, instanceOrderIndex);
                project.patternInstances.push_back({
                    patternInstanceId,
                    canonicalPatternId,
                    MaterialRole::Variation,
                    instanceOrderPath
                });
                project.relationships.push_back({
                    "edge:contains:" + trackId + ":" + patternInstanceId,
                    EdgeType::Contains,
                    EndpointKind::InstrumentRole,
                    trackId,
                    EndpointKind::PatternInstance,
                    patternInstanceId,
                    instanceOrderIndex,
                    instanceOrderPath,
                    "section_variation"
                });
                project.relationships.push_back({
                    "edge:instantiates:" + patternInstanceId + ":" + canonicalPatternId,
                    EdgeType::Instantiates,
                    EndpointKind::PatternInstance,
                    patternInstanceId,
                    EndpointKind::CanonicalPattern,
                    canonicalPatternId,
                    std::nullopt,
                    {},
                    "section_variation"
                });
                project.relationships.push_back({
                    "edge:variation:" + patternInstanceId + ":" + canonicalPatternId,
                    EdgeType::VariationOf,
                    EndpointKind::PatternInstance,
                    patternInstanceId,
                    EndpointKind::CanonicalPattern,
                    canonicalPatternId,
                    std::nullopt,
                    {},
                    "section_variation"
                });
            }
        }
    }

    project.commandLog.push_back({
        nextCommandId(project),
        "duplicate_section_variation",
        "Duplicated " + sourceSectionId + " as variation " + section.id
    });
    return section;
}

void addRoleTrackToSection(ProjectState& project, const std::string& sectionId, const std::string& skeletonId,
    const std::string& skeletonFunction, const InstrumentRoleTrack& track, const Clip& clip) {
    if (!findSection(project, sectionId)) {
        throw std::invalid_argument("role track target section not found");
    }
    if (skeletonId.empty()) {
        throw std::invalid_argument("subsection skeleton id is required");
    }
    if (hasSubsectionSkeleton(project, skeletonId)) {
        throw std::invalid_argument("subsection skeleton id already exists");
    }
    if (track.id.empty()) {
        throw std::invalid_argument("track id is required");
    }
    if (hasTrack(project, track.id)) {
        throw std::invalid_argument("track id already exists");
    }
    if (track.sectionId != sectionId) {
        throw std::invalid_argument("track section must match target section");
    }
    if (track.role.empty()) {
        throw std::invalid_argument("track role is required");
    }
    if (clip.id.empty()) {
        throw std::invalid_argument("clip id is required");
    }
    if (hasClip(project, clip.id)) {
        throw std::invalid_argument("clip id already exists");
    }
    if (clip.sectionId != sectionId) {
        throw std::invalid_argument("clip section must match target section");
    }
    if (clip.trackId != track.id) {
        throw std::invalid_argument("clip track must match role track");
    }
    if (!clip.notes.empty()) {
        throw std::invalid_argument("new role track clip must start empty");
    }

    project.subsectionSkeletons.push_back({skeletonId, sectionId, skeletonFunction});
    project.tracks.push_back(track);
    project.clips.push_back(clip);

    std::size_t skeletonOrderIndex = nextContainsChildIndex(project, EndpointKind::Section, sectionId);
    project.relationships.push_back({
        "edge:contains:" + sectionId + ":" + skeletonId,
        EdgeType::Contains,
        EndpointKind::Section,
        sectionId,
        EndpointKind::SubsectionSkeleton,
        skeletonId,
        skeletonOrderIndex,
        childOrderPath(project, sectionId, skeletonOrderIndex),
        "user_action"
    });
    std::size_t trackOrderIndex = nextContainsChildIndex(project, EndpointKind::SubsectionSkeleton, skeletonId);
    project.relationships.push_back({
        "edge:contains:" + skeletonId + ":" + track.id,
        EdgeType::Contains,
        EndpointKind::SubsectionSkeleton,
        skeletonId,
        EndpointKind::InstrumentRole,
        track.id,
        trackOrderIndex,
        childOrderPath(project, skeletonId, trackOrderIndex),
        "user_action"
    });
    std::size_t clipOrderIndex = nextContainsChildIndex(project, EndpointKind::InstrumentRole, track.id);
    project.relationships.push_back({
        "edge:contains:" + track.id + ":" + clip.id,
        EdgeType::Contains,
        EndpointKind::InstrumentRole,
        track.id,
        EndpointKind::Clip,
        clip.id,
        clipOrderIndex,
        childOrderPath(project, track.id, clipOrderIndex),
        "user_action"
    });
    project.commandLog.push_back({
        nextCommandId(project),
        "add_role_track",
        "Added " + track.role + " role track to " + sectionId
    });
}

ProjectState createNewSongProject(const std::string& projectId, const std::string& title) {
    if (projectId.empty()) {
        throw std::invalid_argument("project id is required");
    }
    if (title.empty()) {
        throw std::invalid_argument("project title is required");
    }

    const auto token = projectIdToken(projectId);
    ProjectState project;
    project.metadata = {"musicgraph-project/v1", projectId, title};
    project.completeSongId = "song-root:" + token;
    ensureDefaultTiming(project);

    addSectionToProject(project, {"section:intro", "Intro", "intro", {0.0, 4.0}});
    addRoleTrackToSection(project, "section:intro", "skeleton:intro:loop", "loop",
        {"track:bass:intro", "section:intro", "bass", "instrument:builtin:sine"},
        {"clip:bass:intro", "section:intro", "track:bass:intro", {}});
    project.commandLog.push_back({
        nextCommandId(project),
        "create_new_song",
        "Created new song " + project.metadata.title
    });
    return project;
}

void assignTrackInstrumentSlot(ProjectState& project, const std::string& trackId, const std::string& instrumentSlotId) {
    if (instrumentSlotId.empty()) {
        throw std::invalid_argument("instrument slot id is required");
    }
    InstrumentRoleTrack* track = findMutableTrack(project, trackId);
    if (!track) {
        throw std::invalid_argument("track not found");
    }
    track->instrumentSlotId = instrumentSlotId;
    project.commandLog.push_back({
        nextCommandId(project),
        "assign_track_instrument",
        "Assigned " + trackId + " to " + instrumentSlotId
    });
}

void assignTrackInstrumentSlot(ProjectState& project, const std::string& trackId, const std::string& instrumentSlotId,
    const InstrumentCatalogPreview& instrumentCatalog) {
    auto instrument = std::find_if(instrumentCatalog.instruments.begin(), instrumentCatalog.instruments.end(), [&](const InstrumentCatalogItem& candidate) {
        return candidate.id == instrumentSlotId;
    });
    if (instrument == instrumentCatalog.instruments.end()) {
        throw std::invalid_argument("instrument slot is not in instrument catalog");
    }
    if (!instrument->available) {
        throw std::invalid_argument("instrument slot is not available");
    }
    assignTrackInstrumentSlot(project, trackId, instrumentSlotId);
}

void setTrackMuted(ProjectState& project, const std::string& trackId, bool muted) {
    InstrumentRoleTrack* track = findMutableTrack(project, trackId);
    if (!track) {
        throw std::invalid_argument("track not found");
    }
    track->muted = muted;
    project.commandLog.push_back({
        nextCommandId(project),
        "set_track_mute",
        std::string(muted ? "Muted " : "Unmuted ") + trackId
    });
}

void setTrackSoloed(ProjectState& project, const std::string& trackId, bool soloed) {
    InstrumentRoleTrack* track = findMutableTrack(project, trackId);
    if (!track) {
        throw std::invalid_argument("track not found");
    }
    track->soloed = soloed;
    project.commandLog.push_back({
        nextCommandId(project),
        "set_track_solo",
        std::string(soloed ? "Soloed " : "Unsoloed ") + trackId
    });
}

void setTrackRecordArmed(ProjectState& project, const std::string& trackId, bool recordArmed) {
    InstrumentRoleTrack* track = findMutableTrack(project, trackId);
    if (!track) {
        throw std::invalid_argument("track not found");
    }
    track->recordArmed = recordArmed;
    project.commandLog.push_back({
        nextCommandId(project),
        "set_track_record_arm",
        std::string(recordArmed ? "Armed " : "Disarmed ") + trackId
    });
}

bool trackIsAudibleForSection(const ProjectState& project, const InstrumentRoleTrack& track) {
    if (track.muted) {
        return false;
    }
    const bool anySoloed = std::any_of(project.tracks.begin(), project.tracks.end(), [&](const InstrumentRoleTrack& candidate) {
        return candidate.sectionId == track.sectionId && candidate.soloed && !candidate.muted;
    });
    return !anySoloed || track.soloed;
}

TempoMapEntry updateProjectTempoAtBeat(ProjectState& project, double beat, double bpm) {
    if (!std::isfinite(beat) || beat < 0.0) {
        throw std::invalid_argument("tempo beat must be finite and non-negative");
    }
    if (!std::isfinite(bpm) || bpm <= 0.0) {
        throw std::invalid_argument("tempo bpm must be finite and positive");
    }

    ensureDefaultTiming(project);
    auto tempo = std::find_if(project.tempoMap.begin(), project.tempoMap.end(), [&](const TempoMapEntry& candidate) {
        return nearlyEqual(candidate.beat, beat);
    });
    if (tempo == project.tempoMap.end()) {
        project.tempoMap.push_back({beat, bpm});
    } else {
        tempo->beat = beat;
        tempo->bpm = bpm;
    }

    std::sort(project.tempoMap.begin(), project.tempoMap.end(), [](const TempoMapEntry& left, const TempoMapEntry& right) {
        return left.beat < right.beat;
    });

    project.commandLog.push_back({
        nextCommandId(project),
        "update_project_tempo",
        "Updated project tempo at beat " + std::to_string(beat) + " to " + std::to_string(bpm) + " bpm"
    });

    return *std::find_if(project.tempoMap.begin(), project.tempoMap.end(), [&](const TempoMapEntry& candidate) {
        return nearlyEqual(candidate.beat, beat);
    });
}

void updateSectionLoop(ProjectState& project, const std::string& sectionId, LoopRange loop) {
    if (loop.endBeat <= loop.startBeat) {
        throw std::invalid_argument("section loop end must be greater than start");
    }
    if (sectionLoopOverlapsOtherSection(project, sectionId, loop)) {
        throw std::invalid_argument("section loop overlaps existing section");
    }

    auto section = std::find_if(project.sections.begin(), project.sections.end(), [&](const Section& candidate) {
        return candidate.id == sectionId;
    });
    if (section == project.sections.end()) {
        throw std::invalid_argument("section not found");
    }

    section->loop = loop;
    project.commandLog.push_back({
        nextCommandId(project),
        "update_section_loop",
        "Updated loop bounds for " + sectionId
    });
}

void updateSectionPurpose(ProjectState& project, const std::string& sectionId, const std::string& purpose) {
    if (!hasNonWhitespace(purpose)) {
        throw std::invalid_argument("section purpose is required");
    }

    auto section = std::find_if(project.sections.begin(), project.sections.end(), [&](const Section& candidate) {
        return candidate.id == sectionId;
    });
    if (section == project.sections.end()) {
        throw std::invalid_argument("section not found");
    }

    section->purpose = purpose;
    project.commandLog.push_back({
        nextCommandId(project),
        "update_section_purpose",
        "Updated purpose for " + sectionId + " to " + purpose
    });
}

void updateSectionLoopPolicy(ProjectState& project, const std::string& sectionId, const std::string& loopPolicy) {
    if (!hasNonWhitespace(loopPolicy)) {
        throw std::invalid_argument("section loop policy is required");
    }

    auto section = std::find_if(project.sections.begin(), project.sections.end(), [&](const Section& candidate) {
        return candidate.id == sectionId;
    });
    if (section == project.sections.end()) {
        throw std::invalid_argument("section not found");
    }

    section->loopPolicy = loopPolicy;
    project.commandLog.push_back({
        nextCommandId(project),
        "update_section_loop_policy",
        "Updated loop policy for " + sectionId + " to " + loopPolicy
    });
}

void updateSectionFamily(ProjectState& project, const std::string& sectionId, const SectionFamily& family) {
    if (!findSection(project, sectionId)) {
        throw std::invalid_argument("section family section not found");
    }
    if (!hasNonWhitespace(family.id)) {
        throw std::invalid_argument("section family id is required");
    }
    if (!hasNonWhitespace(family.name)) {
        throw std::invalid_argument("section family name is required");
    }
    if (!hasNonWhitespace(family.purpose)) {
        throw std::invalid_argument("section family purpose is required");
    }
    if (!hasNonWhitespace(family.mode)) {
        throw std::invalid_argument("section family mode is required");
    }

    if (auto* existing = findMutableSectionFamily(project, family.id)) {
        *existing = family;
    } else {
        project.sectionFamilies.push_back(family);
    }

    project.relationships.erase(std::remove_if(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
        return edge.type == EdgeType::BelongsToFamily
            && edge.sourceKind == EndpointKind::Section
            && edge.sourceId == sectionId
            && edge.targetKind == EndpointKind::SectionFamily;
    }), project.relationships.end());

    project.relationships.push_back({
        "edge:section-family:" + sectionId + ":" + family.id,
        EdgeType::BelongsToFamily,
        EndpointKind::Section,
        sectionId,
        EndpointKind::SectionFamily,
        family.id,
        std::nullopt,
        {},
        "user_action"
    });
    project.commandLog.push_back({
        nextCommandId(project),
        "update_section_family",
        "Updated section family for " + sectionId + " to " + family.id
    });
}

void updateSectionAssetManifest(ProjectState& project, const SectionAssetManifest& manifest) {
    if (!findSection(project, manifest.sectionId)) {
        throw std::invalid_argument("section asset manifest section not found");
    }
    if (manifest.roleAssets.empty()) {
        throw std::invalid_argument("section asset manifest requires at least one role asset");
    }

    std::set<std::string> trackIds;
    for (const auto& asset : manifest.roleAssets) {
        if (!hasNonWhitespace(asset.trackId)) {
            throw std::invalid_argument("section asset role track id is required");
        }
        const auto* track = findTrack(project, asset.trackId);
        if (!track) {
            throw std::invalid_argument("section asset role track not found");
        }
        if (track->sectionId != manifest.sectionId) {
            throw std::invalid_argument("section asset role track must belong to the manifest section");
        }
        if (!trackIds.insert(asset.trackId).second) {
            throw std::invalid_argument("section asset manifest contains duplicate role track");
        }
        if (!hasNonWhitespace(asset.role)) {
            throw std::invalid_argument("section asset role is required");
        }
        if (!hasNonWhitespace(asset.label)) {
            throw std::invalid_argument("section asset label is required");
        }
    }

    if (auto* existing = findMutableSectionAssetManifest(project, manifest.sectionId)) {
        *existing = manifest;
    } else {
        project.sectionAssetManifests.push_back(manifest);
    }
    project.commandLog.push_back({
        nextCommandId(project),
        "update_section_asset_manifest",
        "Updated asset manifest for " + manifest.sectionId + " with " + std::to_string(manifest.roleAssets.size()) + " role assets"
    });
}

void updateSubsectionSkeletonFunction(ProjectState& project, const std::string& skeletonId, const std::string& function) {
    if (!hasNonWhitespace(function)) {
        throw std::invalid_argument("subsection skeleton function is required");
    }

    auto skeleton = std::find_if(project.subsectionSkeletons.begin(), project.subsectionSkeletons.end(), [&](const SubsectionSkeleton& candidate) {
        return candidate.id == skeletonId;
    });
    if (skeleton == project.subsectionSkeletons.end()) {
        throw std::invalid_argument("subsection skeleton not found");
    }

    skeleton->function = function;
    project.commandLog.push_back({
        nextCommandId(project),
        "update_subsection_skeleton_function",
        "Updated function for " + skeletonId + " to " + function
    });
}

void updateSubsectionSkeletonCallResponseGroup(ProjectState& project, const std::string& skeletonId, const CallResponseGroup& group) {
    const auto skeleton = std::find_if(project.subsectionSkeletons.begin(), project.subsectionSkeletons.end(), [&](const SubsectionSkeleton& candidate) {
        return candidate.id == skeletonId;
    });
    if (skeleton == project.subsectionSkeletons.end()) {
        throw std::invalid_argument("subsection skeleton not found");
    }
    if (!hasNonWhitespace(group.id)) {
        throw std::invalid_argument("call response group id is required");
    }
    if (!hasNonWhitespace(group.name)) {
        throw std::invalid_argument("call response group name is required");
    }

    if (auto* existing = findMutableCallResponseGroup(project, group.id)) {
        *existing = group;
    } else {
        project.callResponseGroups.push_back(group);
    }

    project.relationships.erase(std::remove_if(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
        return edge.type == EdgeType::BelongsToFamily
            && edge.sourceKind == EndpointKind::SubsectionSkeleton
            && edge.sourceId == skeletonId
            && edge.targetKind == EndpointKind::CallResponseGroup;
    }), project.relationships.end());

    project.relationships.push_back({
        "edge:call-response:" + skeletonId + ":" + group.id,
        EdgeType::BelongsToFamily,
        EndpointKind::SubsectionSkeleton,
        skeletonId,
        EndpointKind::CallResponseGroup,
        group.id,
        std::nullopt,
        {},
        "user_action"
    });
    project.commandLog.push_back({
        nextCommandId(project),
        "update_skeleton_call_response_group",
        "Updated call response group for " + skeletonId + " to " + group.id
    });
}

void updateCanonicalPatternVariationFamily(ProjectState& project, const std::string& canonicalPatternId, const VariationFamily& family) {
    if (!hasCanonicalPattern(project, canonicalPatternId)) {
        throw std::invalid_argument("canonical pattern not found");
    }
    if (!hasNonWhitespace(family.id)) {
        throw std::invalid_argument("variation family id is required");
    }
    if (!hasNonWhitespace(family.name)) {
        throw std::invalid_argument("variation family name is required");
    }
    if (!hasNonWhitespace(family.variationType)) {
        throw std::invalid_argument("variation family type is required");
    }

    if (auto* existing = findMutableVariationFamily(project, family.id)) {
        *existing = family;
    } else {
        project.variationFamilies.push_back(family);
    }

    project.relationships.erase(std::remove_if(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
        return edge.type == EdgeType::BelongsToFamily
            && edge.sourceKind == EndpointKind::CanonicalPattern
            && edge.sourceId == canonicalPatternId
            && edge.targetKind == EndpointKind::VariationFamily;
    }), project.relationships.end());

    project.relationships.push_back({
        "edge:variation-family:" + canonicalPatternId + ":" + family.id,
        EdgeType::BelongsToFamily,
        EndpointKind::CanonicalPattern,
        canonicalPatternId,
        EndpointKind::VariationFamily,
        family.id,
        std::nullopt,
        {},
        "user_action"
    });
    project.commandLog.push_back({
        nextCommandId(project),
        "update_pattern_variation_family",
        "Updated variation family for " + canonicalPatternId + " to " + family.id
    });
}

void updateCanonicalPatternCollection(ProjectState& project, const std::string& canonicalPatternId, const PatternCollection& collection) {
    if (!hasCanonicalPattern(project, canonicalPatternId)) {
        throw std::invalid_argument("canonical pattern not found");
    }
    if (!hasNonWhitespace(collection.id)) {
        throw std::invalid_argument("pattern collection id is required");
    }
    if (!hasNonWhitespace(collection.name)) {
        throw std::invalid_argument("pattern collection name is required");
    }

    if (auto* existing = findMutablePatternCollection(project, collection.id)) {
        *existing = collection;
    } else {
        project.patternCollections.push_back(collection);
    }

    project.relationships.erase(std::remove_if(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
        return edge.type == EdgeType::BelongsToFamily
            && edge.sourceKind == EndpointKind::CanonicalPattern
            && edge.sourceId == canonicalPatternId
            && edge.targetKind == EndpointKind::PatternCollection;
    }), project.relationships.end());

    project.relationships.push_back({
        "edge:pattern-collection:" + canonicalPatternId + ":" + collection.id,
        EdgeType::BelongsToFamily,
        EndpointKind::CanonicalPattern,
        canonicalPatternId,
        EndpointKind::PatternCollection,
        collection.id,
        std::nullopt,
        {},
        "user_action"
    });
    project.commandLog.push_back({
        nextCommandId(project),
        "update_pattern_collection",
        "Updated pattern collection for " + canonicalPatternId + " to " + collection.id
    });
}

std::vector<ScheduledNote> scheduledNotesForLoopWindow(const ProjectState& project, const std::string& sectionId,
    double windowStartBeat, double windowEndBeat) {
    const Section* section = findSection(project, sectionId);
    if (!section) {
        throw std::invalid_argument("playback section not found");
    }
    if (section->loop.endBeat <= section->loop.startBeat) {
        throw std::invalid_argument("section loop end must be greater than start");
    }

    double start = normalizeBeatToLoop(windowStartBeat, section->loop);
    double end = normalizeBeatToLoop(windowEndBeat, section->loop);
    bool wraps = end <= start + kBeatEpsilon;
    double loopLength = section->loop.endBeat - section->loop.startBeat;

    std::vector<ScheduledNote> scheduled;
    for (const auto& clip : project.clips) {
        if (clip.sectionId != sectionId) {
            continue;
        }
        const InstrumentRoleTrack* track = findTrack(project, clip.trackId);
        if (!track || !trackIsAudibleForSection(project, *track)) {
            continue;
        }
        for (const auto& note : playableClipNotes(clip)) {
            double noteStart = normalizeBeatToLoop(note.startBeat, section->loop);
            bool inWindow = false;
            double triggerOffset = 0.0;
            if (wraps) {
                if (beatInHalfOpenWindow(noteStart, start, section->loop.endBeat)) {
                    inWindow = true;
                    triggerOffset = noteStart - start;
                } else if (beatInHalfOpenWindow(noteStart, section->loop.startBeat, end)) {
                    inWindow = true;
                    triggerOffset = (section->loop.endBeat - start) + (noteStart - section->loop.startBeat);
                }
            } else if (beatInHalfOpenWindow(noteStart, start, end)) {
                inWindow = true;
                triggerOffset = noteStart - start;
            }
            if (!inWindow) {
                continue;
            }
            scheduled.push_back({
                clip.trackId,
                clip.id,
                note.id,
                note.pitch,
                note.velocity,
                noteStart,
                note.durationBeats,
                std::min(triggerOffset, loopLength)
            });
        }
    }

    std::sort(scheduled.begin(), scheduled.end(), [](const ScheduledNote& left, const ScheduledNote& right) {
        if (!nearlyEqual(left.triggerOffsetBeats, right.triggerOffsetBeats)) {
            return left.triggerOffsetBeats < right.triggerOffsetBeats;
        }
        return left.noteId < right.noteId;
    });
    return scheduled;
}

std::vector<ScheduledNote> scheduledProposalNotesForLoopWindow(const ProjectState& project, const std::string& proposalId,
    double windowStartBeat, double windowEndBeat) {
    const Proposal* proposal = findProposal(project, proposalId);
    if (!proposal) {
        throw std::invalid_argument("proposal not found");
    }
    if (proposal->status != ProposalStatus::Pending && proposal->status != ProposalStatus::Auditioned) {
        throw std::invalid_argument("proposal is not auditionable");
    }
    Proposal validatedProposal = *proposal;
    validatedProposal.status = ProposalStatus::Pending;
    validatePendingProposalImport(
        project,
        validatedProposal,
        validatedProposal.sectionId,
        validatedProposal.trackId,
        validatedProposal.instrumentRole);
    const Section* section = findSection(project, proposal->sectionId);
    if (!section) {
        throw std::invalid_argument("proposal section not found");
    }
    if (section->loop.endBeat <= section->loop.startBeat) {
        throw std::invalid_argument("proposal section loop end must be greater than start");
    }

    double start = normalizeBeatToLoop(windowStartBeat, section->loop);
    double end = normalizeBeatToLoop(windowEndBeat, section->loop);
    bool wraps = end <= start + kBeatEpsilon;
    double loopLength = section->loop.endBeat - section->loop.startBeat;

    std::vector<ScheduledNote> scheduled;
    for (std::size_t i = 0; i < proposal->notes.size(); ++i) {
        const auto& note = proposal->notes[i];
        double noteStart = normalizeBeatToLoop(note.startBeat, section->loop);
        bool inWindow = false;
        double triggerOffset = 0.0;
        if (wraps) {
            if (beatInHalfOpenWindow(noteStart, start, section->loop.endBeat)) {
                inWindow = true;
                triggerOffset = noteStart - start;
            } else if (beatInHalfOpenWindow(noteStart, section->loop.startBeat, end)) {
                inWindow = true;
                triggerOffset = (section->loop.endBeat - start) + (noteStart - section->loop.startBeat);
            }
        } else if (beatInHalfOpenWindow(noteStart, start, end)) {
            inWindow = true;
            triggerOffset = noteStart - start;
        }
        if (!inWindow) {
            continue;
        }
        scheduled.push_back({
            proposal->trackId,
            proposal->id,
            note.id.empty() ? proposal->id + ":note:" + std::to_string(i + 1) : note.id,
            note.pitch,
            note.velocity,
            noteStart,
            note.durationBeats,
            std::min(triggerOffset, loopLength)
        });
    }

    std::sort(scheduled.begin(), scheduled.end(), [](const ScheduledNote& left, const ScheduledNote& right) {
        if (!nearlyEqual(left.triggerOffsetBeats, right.triggerOffsetBeats)) {
            return left.triggerOffsetBeats < right.triggerOffsetBeats;
        }
        return left.noteId < right.noteId;
    });
    return scheduled;
}

PatternInstance promoteClipNotesToCanonicalPattern(ProjectState& project, const std::string& clipId,
    const std::string& canonicalPatternId, const std::string& patternInstanceId, const std::string& patternName) {
    if (canonicalPatternId.empty()) {
        throw std::invalid_argument("canonical pattern id is required");
    }
    if (hasCanonicalPattern(project, canonicalPatternId)) {
        throw std::invalid_argument("canonical pattern id already exists");
    }
    if (patternInstanceId.empty()) {
        throw std::invalid_argument("pattern instance id is required");
    }
    if (hasPatternInstance(project, patternInstanceId)) {
        throw std::invalid_argument("pattern instance id already exists");
    }
    Clip* clip = findClipById(project, clipId);
    if (!clip) {
        throw std::invalid_argument("clip not found");
    }
    const auto& sourceNotes = playableClipNotes(*clip);
    if (sourceNotes.empty()) {
        throw std::invalid_argument("cannot promote an empty clip");
    }
    const InstrumentRoleTrack* track = findTrack(project, clip->trackId);
    if (!track) {
        throw std::invalid_argument("clip track not found");
    }
    if (track->sectionId != clip->sectionId) {
        throw std::invalid_argument("clip section must match track section");
    }

    std::size_t instanceOrderIndex = nextContainsChildIndex(project, EndpointKind::InstrumentRole, track->id);
    PatternInstance instance{
        patternInstanceId,
        canonicalPatternId,
        MaterialRole::NewMaterial,
        childOrderPath(project, track->id, instanceOrderIndex)
    };
    project.canonicalPatterns.push_back({
        canonicalPatternId,
        patternName.empty() ? canonicalPatternId : patternName,
        track->role,
        ""
    });
    project.patternInstances.push_back(instance);
    project.relationships.push_back({
        "edge:contains:" + track->id + ":" + patternInstanceId,
        EdgeType::Contains,
        EndpointKind::InstrumentRole,
        track->id,
        EndpointKind::PatternInstance,
        patternInstanceId,
        instanceOrderIndex,
        instance.orderPath,
        "promoted_recorded_clip"
    });
    project.relationships.push_back({
        "edge:instantiates:" + patternInstanceId + ":" + canonicalPatternId,
        EdgeType::Instantiates,
        EndpointKind::PatternInstance,
        patternInstanceId,
        EndpointKind::CanonicalPattern,
        canonicalPatternId,
        std::nullopt,
        {},
        "promoted_recorded_clip"
    });
    for (std::size_t noteIndex = 0; noteIndex < sourceNotes.size(); ++noteIndex) {
        const auto& note = sourceNotes[noteIndex];
        project.relationships.push_back({
            "edge:contains:" + patternInstanceId + ":" + note.id,
            EdgeType::Contains,
            EndpointKind::PatternInstance,
            patternInstanceId,
            EndpointKind::Note,
            note.id,
            noteIndex,
            childOrderPath(project, patternInstanceId, noteIndex),
            "promoted_recorded_clip"
        });
    }
    project.commandLog.push_back({
        nextCommandId(project),
        "promote_clip_to_canonical_pattern",
        "Promoted " + clipId + " to canonical pattern " + canonicalPatternId
    });
    return instance;
}

TakeLane createTakeLaneFromClip(ProjectState& project, const std::string& clipId,
    const std::string& takeLaneId, const std::string& takeLaneName) {
    if (takeLaneId.empty()) {
        throw std::invalid_argument("take lane id is required");
    }
    Clip* clip = findClipById(project, clipId);
    if (!clip) {
        throw std::invalid_argument("clip not found");
    }
    if (std::any_of(clip->takeLanes.begin(), clip->takeLanes.end(), [&](const TakeLane& takeLane) {
            return takeLane.id == takeLaneId;
        })) {
        throw std::invalid_argument("take lane id already exists");
    }

    const auto& sourceNotes = playableClipNotes(*clip);
    if (sourceNotes.empty()) {
        throw std::invalid_argument("cannot create a take lane from an empty clip");
    }

    for (auto& takeLane : clip->takeLanes) {
        takeLane.active = false;
    }

    TakeLane takeLane;
    takeLane.id = takeLaneId;
    takeLane.name = takeLaneName.empty() ? takeLaneId : takeLaneName;
    takeLane.active = true;
    takeLane.notes.reserve(sourceNotes.size());

    for (std::size_t noteIndex = 0; noteIndex < sourceNotes.size(); ++noteIndex) {
        NoteEvent note = sourceNotes[noteIndex];
        note.id = takeLaneId + ":note:" + std::to_string(noteIndex + 1);
        if (hasNote(project, note.id)) {
            throw std::invalid_argument("generated take lane note id already exists");
        }
        std::size_t orderIndex = nextContainsChildIndex(project, EndpointKind::Clip, clip->id);
        auto orderPath = childOrderPath(project, clip->id, orderIndex);
        takeLane.notes.push_back(note);
        project.relationships.push_back({
            "edge:contains:" + clip->id + ":" + note.id,
            EdgeType::Contains,
            EndpointKind::Clip,
            clip->id,
            EndpointKind::Note,
            note.id,
            orderIndex,
            orderPath,
            "take_lane_snapshot"
        });
    }

    clip->takeLanes.push_back(takeLane);
    project.commandLog.push_back({
        nextCommandId(project),
        "create_take_lane",
        "Created take lane " + takeLaneId + " from " + clipId
    });
    return takeLane;
}

void setActiveTakeLane(ProjectState& project, const std::string& clipId, const std::string& takeLaneId) {
    Clip* clip = findClipById(project, clipId);
    if (!clip) {
        throw std::invalid_argument("clip not found");
    }
    bool found = false;
    for (auto& takeLane : clip->takeLanes) {
        takeLane.active = takeLane.id == takeLaneId;
        found = found || takeLane.active;
    }
    if (!found) {
        throw std::invalid_argument("take lane not found");
    }
    project.commandLog.push_back({
        nextCommandId(project),
        "set_active_take_lane",
        "Activated take lane " + takeLaneId + " for " + clipId
    });
}

LoopTransport createLoopTransport(const ProjectState& project, const std::string& sectionId, const std::string& trackId,
    double gridSize) {
    const Section* section = findSection(project, sectionId);
    if (!section) {
        throw std::invalid_argument("transport section not found");
    }
    if (section->loop.endBeat <= section->loop.startBeat) {
        throw std::invalid_argument("transport section loop end must be greater than start");
    }
    if (gridSize <= 0.0) {
        throw std::invalid_argument("transport grid size must be positive");
    }
    const InstrumentRoleTrack* track = findTrack(project, trackId);
    if (!track) {
        throw std::invalid_argument("transport track not found");
    }
    if (track->sectionId != sectionId) {
        throw std::invalid_argument("transport track is not in target section");
    }
    return LoopTransport{
        sectionId,
        trackId,
        section->loop.startBeat,
        section->loop.startBeat,
        gridSize,
        true,
        true
    };
}

LoopTransportAdvance advanceLoopTransport(const ProjectState& project, LoopTransport& transport, double elapsedBeats) {
    const Section* section = findSection(project, transport.sectionId);
    if (!section) {
        throw std::invalid_argument("transport section not found");
    }
    if (section->loop.endBeat <= section->loop.startBeat) {
        throw std::invalid_argument("transport section loop end must be greater than start");
    }
    if (elapsedBeats < 0.0) {
        throw std::invalid_argument("transport elapsed beats must not be negative");
    }
    const InstrumentRoleTrack* track = findTrack(project, transport.trackId);
    if (!track) {
        throw std::invalid_argument("transport track not found");
    }
    if (track->sectionId != transport.sectionId) {
        throw std::invalid_argument("transport track is not in target section");
    }

    double previousBeat = normalizeBeatToLoop(transport.absoluteBeat, section->loop);
    double loopLength = section->loop.endBeat - section->loop.startBeat;
    double previousLoopIndex = std::floor((transport.absoluteBeat - section->loop.startBeat) / loopLength);
    double absoluteNextBeat = transport.absoluteBeat + elapsedBeats;
    double nextLoopIndex = std::floor((absoluteNextBeat - section->loop.startBeat) / loopLength);
    bool wrapped = nextLoopIndex > previousLoopIndex;
    double currentBeat = normalizeBeatToLoop(absoluteNextBeat, section->loop);

    std::vector<ScheduledNote> scheduled;
    if (transport.loopEnabled && elapsedBeats > kBeatEpsilon) {
        scheduled = scheduledNotesForLoopWindow(project, transport.sectionId, previousBeat, currentBeat);
        scheduled.erase(std::remove_if(scheduled.begin(), scheduled.end(), [&](const ScheduledNote& note) {
            return note.trackId != transport.trackId;
        }), scheduled.end());
        for (auto& note : scheduled) {
            if (note.triggerOffsetBeats > elapsedBeats && elapsedBeats < loopLength) {
                note.triggerOffsetBeats = elapsedBeats;
            }
        }
    }

    transport.cursorBeat = currentBeat;
    transport.absoluteBeat = absoluteNextBeat;
    return LoopTransportAdvance{
        previousBeat,
        currentBeat,
        wrapped,
        scheduled
    };
}

QuantizedMonitorNote scheduleQuantizedMonitorNote(const ProjectState& project, const LoopTransport& transport,
    int pitch, int velocity, double rawNoteOnAbsoluteBeat) {
    const Section* section = findSection(project, transport.sectionId);
    if (!section) {
        throw std::invalid_argument("monitor section not found");
    }
    if (section->loop.endBeat <= section->loop.startBeat) {
        throw std::invalid_argument("monitor section loop end must be greater than start");
    }
    if (transport.gridSize <= 0.0) {
        throw std::invalid_argument("monitor grid size must be positive");
    }
    const InstrumentRoleTrack* track = findTrack(project, transport.trackId);
    if (!track) {
        throw std::invalid_argument("monitor track not found");
    }
    if (track->sectionId != transport.sectionId) {
        throw std::invalid_argument("monitor track is not in target section");
    }
    if (pitch < 0 || pitch > 127) {
        throw std::invalid_argument("monitor pitch must be 0..127");
    }
    if (velocity < 0 || velocity > 127) {
        throw std::invalid_argument("monitor velocity must be 0..127");
    }

    double loopLength = section->loop.endBeat - section->loop.startBeat;
    double scheduledBeat = nextGridBeat(rawNoteOnAbsoluteBeat, transport.gridSize, section->loop);
    double rawLoopIndex = std::floor((rawNoteOnAbsoluteBeat - section->loop.startBeat) / loopLength);
    double scheduledAbsolute = section->loop.startBeat + rawLoopIndex * loopLength + (scheduledBeat - section->loop.startBeat);
    while (scheduledAbsolute < rawNoteOnAbsoluteBeat - kBeatEpsilon) {
        scheduledAbsolute += loopLength;
    }

    return QuantizedMonitorNote{
        transport.trackId,
        pitch,
        velocity,
        rawNoteOnAbsoluteBeat,
        scheduledBeat,
        scheduledAbsolute,
        std::max(0.0, scheduledAbsolute - transport.absoluteBeat)
    };
}

NoteEvent recordLoopTransportMidiNote(ProjectState& project, const LoopTransport& transport,
    int pitch, int velocity, double rawNoteOnAbsoluteBeat, double rawNoteOffAbsoluteBeat) {
    if (!transport.overdubEnabled) {
        throw std::invalid_argument("transport overdub is disabled");
    }
    if (rawNoteOffAbsoluteBeat < rawNoteOnAbsoluteBeat) {
        throw std::invalid_argument("transport note-off must not precede note-on");
    }
    return recordQuantizedMidiNote(
        project,
        transport.sectionId,
        transport.trackId,
        pitch,
        velocity,
        rawNoteOnAbsoluteBeat,
        rawNoteOffAbsoluteBeat,
        transport.gridSize);
}

RawPerformanceEvent captureRawPerformanceEvent(ProjectState& project, const std::string& type,
    double beat, int pitch, int velocity) {
    if (type != "note_on" && type != "note_off") {
        throw std::invalid_argument("raw performance event type must be note_on or note_off");
    }
    if (pitch < 0 || pitch > 127) {
        throw std::invalid_argument("raw performance event pitch must be 0..127");
    }
    if (velocity < 0 || velocity > 127) {
        throw std::invalid_argument("raw performance event velocity must be 0..127");
    }
    std::string rawIdType = type == "note_on" ? "note-on" : "note-off";
    RawPerformanceEvent event{
        nextRawEventId(project, rawIdType),
        type,
        beat,
        pitch,
        velocity
    };
    project.rawPerformanceEvents.push_back(event);
    project.commandLog.push_back({
        nextCommandId(project),
        "capture_raw_performance_event",
        "Captured raw MIDI " + type + " event"
    });
    return event;
}

NoteEvent recordQuantizedMidiNoteFromRawEvents(ProjectState& project, const std::string& sectionId, const std::string& trackId,
    int pitch, int velocity, const std::string& rawNoteOnEventId, const std::string& rawNoteOffEventId, double gridSize) {
    const RawPerformanceEvent* rawOn = findRawPerformanceEvent(project, rawNoteOnEventId);
    const RawPerformanceEvent* rawOff = findRawPerformanceEvent(project, rawNoteOffEventId);
    if (!rawOn || !rawOff) {
        throw std::invalid_argument("record raw MIDI event id not found");
    }
    if (rawOn->type != "note_on" || rawOff->type != "note_off") {
        throw std::invalid_argument("record raw MIDI event types must be note_on then note_off");
    }
    if (rawOn->pitch != pitch || rawOff->pitch != pitch) {
        throw std::invalid_argument("record raw MIDI event pitch mismatch");
    }
    const Section* section = findSection(project, sectionId);
    if (!section) {
        throw std::invalid_argument("record target section not found");
    }
    const InstrumentRoleTrack* track = findTrack(project, trackId);
    if (!track) {
        throw std::invalid_argument("record target track not found");
    }
    if (track->sectionId != sectionId) {
        throw std::invalid_argument("record target track is not in target section");
    }
    if (!track->recordArmed) {
        throw std::invalid_argument("record target track is not record armed");
    }
    Clip* clip = findClip(project, sectionId, trackId);
    if (!clip) {
        throw std::invalid_argument("record target clip not found");
    }

    auto quantized = quantizeRecordedNote(rawOn->beat, rawOff->beat, gridSize, section->loop);
    auto segments = splitOrWrapAcrossLoop(quantized, section->loop);
    if (segments.empty()) {
        throw std::invalid_argument("recorded note produced no committed segments");
    }

    NoteEvent firstCommitted;
    TakeLane* targetTakeLane = activeTakeLane(*clip);
    std::size_t segmentIndex = 0;
    for (const auto& segment : segments) {
        NoteEvent note;
        note.id = nextNoteId(project);
        if (segments.size() > 1) {
            note.id += ":part:" + std::to_string(segmentIndex);
        }
        note.pitch = pitch;
        note.velocity = velocity;
        note.startBeat = segment.committedStartBeat;
        note.durationBeats = segment.committedDurationBeats;
        note.source = "recorded";
        note.rawPerformanceEventIds = {rawNoteOnEventId, rawNoteOffEventId};
        note.provenanceIds = note.rawPerformanceEventIds;

        if (segmentIndex == 0) {
            firstCommitted = note;
        }
        std::size_t orderIndex = nextContainsChildIndex(project, EndpointKind::Clip, clip->id);
        std::string noteId = note.id;
        auto orderPath = childOrderPath(project, clip->id, orderIndex);
        if (targetTakeLane) {
            targetTakeLane->notes.push_back(std::move(note));
        } else {
            clip->notes.push_back(std::move(note));
        }
        project.relationships.push_back({
            "edge:contains:" + clip->id + ":" + noteId,
            EdgeType::Contains,
            EndpointKind::Clip,
            clip->id,
            EndpointKind::Note,
            noteId,
            orderIndex,
            orderPath,
            "recorded_user_action"
        });
        ++segmentIndex;
    }

    project.commandLog.push_back({
        nextCommandId(project),
        "record_quantized_midi_note",
        "Recorded MIDI note into " + trackId + " using next-grid monitoring"
    });
    return firstCommitted;
}

NoteEvent recordQuantizedMidiNote(ProjectState& project, const std::string& sectionId, const std::string& trackId,
    int pitch, int velocity, double rawNoteOnBeat, double rawNoteOffBeat, double gridSize) {
    const Section* section = findSection(project, sectionId);
    if (!section) {
        throw std::invalid_argument("record target section not found");
    }
    const InstrumentRoleTrack* track = findTrack(project, trackId);
    if (!track) {
        throw std::invalid_argument("record target track not found");
    }
    if (track->sectionId != sectionId) {
        throw std::invalid_argument("record target track is not in target section");
    }
    if (!track->recordArmed) {
        throw std::invalid_argument("record target track is not record armed");
    }
    if (!findClip(project, sectionId, trackId)) {
        throw std::invalid_argument("record target clip not found");
    }
    quantizeRecordedNote(rawNoteOnBeat, rawNoteOffBeat, gridSize, section->loop);
    auto rawOn = captureRawPerformanceEvent(project, "note_on", rawNoteOnBeat, pitch, velocity);
    auto rawOff = captureRawPerformanceEvent(project, "note_off", rawNoteOffBeat, pitch, 0);
    return recordQuantizedMidiNoteFromRawEvents(project, sectionId, trackId, pitch, velocity, rawOn.id, rawOff.id, gridSize);
}

NoteEvent drawNoteIntoClip(ProjectState& project, const std::string& sectionId, const std::string& trackId,
    int pitch, int velocity, double startBeat, double durationBeats) {
    const Section* section = findSection(project, sectionId);
    if (!section) {
        throw std::invalid_argument("draw target section not found");
    }
    const InstrumentRoleTrack* track = findTrack(project, trackId);
    if (!track) {
        throw std::invalid_argument("draw target track not found");
    }
    if (track->sectionId != sectionId) {
        throw std::invalid_argument("draw target track is not in target section");
    }
    Clip* clip = findClip(project, sectionId, trackId);
    if (!clip) {
        throw std::invalid_argument("draw target clip not found");
    }
    validateEditableNoteValues(pitch, velocity, startBeat, durationBeats);
    if (startBeat < section->loop.startBeat || startBeat >= section->loop.endBeat) {
        throw std::invalid_argument("drawn note start must be inside the section loop");
    }
    if (startBeat + durationBeats > section->loop.endBeat + kBeatEpsilon) {
        throw std::invalid_argument("drawn note duration must fit inside the section loop");
    }

    NoteEvent note;
    note.id = nextNoteId(project);
    note.pitch = pitch;
    note.velocity = velocity;
    note.startBeat = startBeat;
    note.durationBeats = durationBeats;
    note.source = "drawn";
    note.provenanceIds = {"user:drawn-note"};

    const std::size_t orderIndex = nextContainsChildIndex(project, EndpointKind::Clip, clip->id);
    const auto orderPath = childOrderPath(project, clip->id, orderIndex);
    const auto noteId = note.id;
    if (auto* takeLane = activeTakeLane(*clip)) {
        takeLane->notes.push_back(note);
    } else {
        clip->notes.push_back(note);
    }
    project.relationships.push_back({
        "edge:contains:" + clip->id + ":" + noteId,
        EdgeType::Contains,
        EndpointKind::Clip,
        clip->id,
        EndpointKind::Note,
        noteId,
        orderIndex,
        orderPath,
        "drawn_user_action"
    });
    project.commandLog.push_back({
        nextCommandId(project),
        "draw_note",
        "Drew note into " + trackId
    });
    return note;
}

void updateNoteEvent(ProjectState& project, const std::string& noteId, int pitch, int velocity,
    double startBeat, double durationBeats) {
    NoteEvent* note = findMutableNote(project, noteId);
    if (!note) {
        throw std::invalid_argument("note not found");
    }
    validateEditableNoteValues(pitch, velocity, startBeat, durationBeats);

    note->pitch = pitch;
    note->velocity = velocity;
    note->startBeat = startBeat;
    note->durationBeats = durationBeats;
    project.commandLog.push_back({
        nextCommandId(project),
        "update_note",
        "Updated note " + noteId
    });
}

void moveNoteEvents(ProjectState& project, const std::vector<std::string>& noteIds, double deltaBeats) {
    if (!std::isfinite(deltaBeats)) {
        throw std::invalid_argument("note move delta must be finite");
    }
    auto unique = validatedUniqueNoteSelection(project, noteIds);
    for (const auto& noteId : unique) {
        const NoteEvent* note = findMutableNote(project, noteId);
        validateEditableNoteValues(note->pitch, note->velocity, note->startBeat + deltaBeats, note->durationBeats);
    }
    for (const auto& noteId : unique) {
        NoteEvent* note = findMutableNote(project, noteId);
        note->startBeat += deltaBeats;
    }
    project.commandLog.push_back({
        nextCommandId(project),
        "move_notes",
        "Moved " + std::to_string(unique.size()) + " note(s)"
    });
}

void resizeNoteEvents(ProjectState& project, const std::vector<std::string>& noteIds, double deltaDurationBeats) {
    if (!std::isfinite(deltaDurationBeats)) {
        throw std::invalid_argument("note resize delta must be finite");
    }
    auto unique = validatedUniqueNoteSelection(project, noteIds);
    for (const auto& noteId : unique) {
        const NoteEvent* note = findMutableNote(project, noteId);
        validateEditableNoteValues(note->pitch, note->velocity, note->startBeat, note->durationBeats + deltaDurationBeats);
    }
    for (const auto& noteId : unique) {
        NoteEvent* note = findMutableNote(project, noteId);
        note->durationBeats += deltaDurationBeats;
    }
    project.commandLog.push_back({
        nextCommandId(project),
        "resize_notes",
        "Resized " + std::to_string(unique.size()) + " note(s)"
    });
}

void transposeNoteEvents(ProjectState& project, const std::vector<std::string>& noteIds, int semitones) {
    auto unique = validatedUniqueNoteSelection(project, noteIds);
    for (const auto& noteId : unique) {
        const NoteEvent* note = findMutableNote(project, noteId);
        validateEditableNoteValues(note->pitch + semitones, note->velocity, note->startBeat, note->durationBeats);
    }
    for (const auto& noteId : unique) {
        NoteEvent* note = findMutableNote(project, noteId);
        note->pitch += semitones;
    }
    project.commandLog.push_back({
        nextCommandId(project),
        "transpose_notes",
        "Transposed " + std::to_string(unique.size()) + " note(s)"
    });
}

void deleteNoteEvent(ProjectState& project, const std::string& noteId) {
    if (!removeNoteWithoutCommand(project, noteId)) {
        throw std::invalid_argument("note not found");
    }

    project.commandLog.push_back({
        nextCommandId(project),
        "delete_note",
        "Deleted note " + noteId
    });
}

void deleteNoteEvents(ProjectState& project, const std::vector<std::string>& noteIds) {
    auto unique = validatedUniqueNoteSelection(project, noteIds);
    for (const auto& noteId : unique) {
        if (!removeNoteWithoutCommand(project, noteId)) {
            throw std::invalid_argument("note not found: " + noteId);
        }
    }
    project.commandLog.push_back({
        nextCommandId(project),
        "delete_notes",
        "Deleted " + std::to_string(unique.size()) + " note(s)"
    });
}

const NoteEvent* findNoteById(const ProjectState& project, const std::string& noteId) {
    for (const auto& clip : project.clips) {
        const auto note = std::find_if(clip.notes.begin(), clip.notes.end(), [&](const NoteEvent& candidate) {
            return candidate.id == noteId;
        });
        if (note != clip.notes.end()) {
            return &*note;
        }
        for (const auto& takeLane : clip.takeLanes) {
            const auto takeNote = std::find_if(takeLane.notes.begin(), takeLane.notes.end(), [&](const NoteEvent& candidate) {
                return candidate.id == noteId;
            });
            if (takeNote != takeLane.notes.end()) {
                return &*takeNote;
            }
        }
    }
    return nullptr;
}

bool clipContainsNote(const Clip& clip, const std::string& noteId) {
    const auto note = std::find_if(clip.notes.begin(), clip.notes.end(), [&](const NoteEvent& candidate) {
        return candidate.id == noteId;
    });
    if (note != clip.notes.end()) {
        return true;
    }
    for (const auto& takeLane : clip.takeLanes) {
        const auto takeNote = std::find_if(takeLane.notes.begin(), takeLane.notes.end(), [&](const NoteEvent& candidate) {
            return candidate.id == noteId;
        });
        if (takeNote != takeLane.notes.end()) {
            return true;
        }
    }
    return false;
}

void validatePendingProposalImport(
    const ProjectState& project,
    const Proposal& proposal,
    const std::string& expectedSectionId,
    const std::string& expectedTrackId,
    const std::string& expectedInstrumentRole) {
    if (proposal.status != ProposalStatus::Pending) {
        throw std::invalid_argument("proposal import must remain pending for review");
    }
    if (expectedSectionId.empty() || expectedTrackId.empty() || expectedInstrumentRole.empty()) {
        throw std::invalid_argument("proposal import expected target is incomplete");
    }
    if (proposal.sectionId != expectedSectionId
            || proposal.trackId != expectedTrackId
            || proposal.instrumentRole != expectedInstrumentRole) {
        throw std::invalid_argument("proposal target does not match the expected section/track/role");
    }

    const Section* section = findSection(project, proposal.sectionId);
    if (!section) {
        throw std::invalid_argument("proposal target section not found");
    }
    if (section->loop.endBeat <= section->loop.startBeat + kBeatEpsilon) {
        throw std::invalid_argument("proposal target section loop is invalid");
    }

    const InstrumentRoleTrack* track = findTrack(project, proposal.trackId);
    if (!track) {
        throw std::invalid_argument("proposal target track not found");
    }
    if (track->sectionId != proposal.sectionId || track->role != proposal.instrumentRole) {
        throw std::invalid_argument("proposal target does not match the target section/track/role");
    }

    for (std::size_t index = 0; index < proposal.notes.size(); ++index) {
        const auto& note = proposal.notes[index];
        validateProposalNote(note);
        if (note.startBeat < section->loop.startBeat - kBeatEpsilon
                || note.startBeat >= section->loop.endBeat - kBeatEpsilon
                || note.startBeat + note.durationBeats > section->loop.endBeat + kBeatEpsilon) {
            throw std::invalid_argument("proposal note " + std::to_string(index) + " must fit inside the target section loop");
        }

        const auto sourceClipId = provenanceValue(note, "source-graph-clip:");
        const auto sourceNoteId = provenanceValue(note, "source-graph-note:");
        if (sourceClipId.has_value()) {
            const Clip* sourceClip = findClipById(project, *sourceClipId);
            if (!sourceClip) {
                throw std::invalid_argument("proposal note " + std::to_string(index) + " source graph clip is not present");
            }
            if (sourceNoteId.has_value() && !clipContainsNote(*sourceClip, *sourceNoteId)) {
                throw std::invalid_argument("proposal note " + std::to_string(index) + " source graph note is not present in source graph clip");
            }
        } else if (sourceNoteId.has_value() && !findNoteById(project, *sourceNoteId)) {
            throw std::invalid_argument("proposal note " + std::to_string(index) + " source graph note is not present");
        }
    }
}

void addPendingProposal(ProjectState& project, const Proposal& proposal) {
    if (proposal.id.empty()) {
        throw std::invalid_argument("proposal id is required");
    }
    if (proposal.status != ProposalStatus::Pending) {
        throw std::invalid_argument("only pending proposals can be added");
    }
    if (hasProposal(project, proposal.id)) {
        throw std::invalid_argument("proposal id already exists");
    }
    if (proposal.notes.empty()) {
        throw std::invalid_argument("proposal notes cannot be empty");
    }
    validatePendingProposalImport(project, proposal, proposal.sectionId, proposal.trackId, proposal.instrumentRole);
    project.proposals.push_back(proposal);
    project.commandLog.push_back({
        nextCommandId(project),
        "add_pending_proposal",
        "Added pending proposal " + proposal.id
    });
}

void auditionProposal(ProjectState& project, const std::string& proposalId) {
    Proposal* proposal = findProposal(project, proposalId);
    if (!proposal) {
        throw std::invalid_argument("proposal not found");
    }
    if (proposal->status != ProposalStatus::Pending && proposal->status != ProposalStatus::Auditioned) {
        throw std::invalid_argument("proposal cannot be auditioned from current status");
    }
    Proposal validatedProposal = *proposal;
    validatedProposal.status = ProposalStatus::Pending;
    validatePendingProposalImport(
        project,
        validatedProposal,
        validatedProposal.sectionId,
        validatedProposal.trackId,
        validatedProposal.instrumentRole);
    proposal->status = ProposalStatus::Auditioned;
    project.commandLog.push_back({
        nextCommandId(project),
        "audition_proposal",
        "Auditioned proposal " + proposal->id
    });
}

void rejectProposal(ProjectState& project, const std::string& proposalId) {
    Proposal* proposal = findProposal(project, proposalId);
    if (!proposal) {
        throw std::invalid_argument("proposal not found");
    }
    if (proposal->status != ProposalStatus::Pending && proposal->status != ProposalStatus::Auditioned) {
        throw std::invalid_argument("proposal cannot be rejected from current status");
    }
    proposal->status = ProposalStatus::Rejected;
    project.commandLog.push_back({
        nextCommandId(project),
        "reject_proposal",
        "Rejected proposal " + proposal->id
    });
}

void replaceProposalNotes(ProjectState& project, const std::string& proposalId, const std::vector<NoteEvent>& notes) {
    Proposal* proposal = findProposal(project, proposalId);
    if (!proposal) {
        throw std::invalid_argument("proposal not found");
    }
    if (proposal->status != ProposalStatus::Pending && proposal->status != ProposalStatus::Auditioned) {
        throw std::invalid_argument("proposal notes cannot be edited from current status");
    }
    if (notes.empty()) {
        throw std::invalid_argument("proposal notes cannot be empty");
    }
    Proposal edited = *proposal;
    edited.status = ProposalStatus::Pending;
    edited.notes = notes;
    validatePendingProposalImport(project, edited, edited.sectionId, edited.trackId, edited.instrumentRole);
    proposal->notes = notes;
    project.commandLog.push_back({
        nextCommandId(project),
        "replace_proposal_notes",
        "Edited proposal notes for " + proposal->id
    });
}

AcceptedProposal acceptProposalNotesIntoProject(ProjectState& project, const std::string& proposalId, const std::vector<std::size_t>& noteIndices) {
    Proposal* proposal = findProposal(project, proposalId);
    if (!proposal) {
        throw std::invalid_argument("proposal not found");
    }
    if (proposal->status != ProposalStatus::Pending && proposal->status != ProposalStatus::Auditioned) {
        throw std::invalid_argument("proposal is not accept-ready");
    }
    Proposal validatedProposal = *proposal;
    validatedProposal.status = ProposalStatus::Pending;
    validatePendingProposalImport(
        project,
        validatedProposal,
        validatedProposal.sectionId,
        validatedProposal.trackId,
        validatedProposal.instrumentRole);
    if (noteIndices.empty()) {
        throw std::invalid_argument("accepted proposal note selection cannot be empty");
    }

    if (proposal->trackId.empty()) {
        throw std::invalid_argument("proposal target track is required");
    }
    Clip* clip = findClip(project, proposal->sectionId, proposal->trackId);
    if (!clip) {
        throw std::invalid_argument("proposal target clip not found");
    }

    std::set<std::size_t> selected(noteIndices.begin(), noteIndices.end());
    Proposal selectedProposal = *proposal;
    selectedProposal.notes.clear();
    for (std::size_t index : selected) {
        if (index >= proposal->notes.size()) {
            throw std::invalid_argument("proposal note selection index is out of range");
        }
        selectedProposal.notes.push_back(proposal->notes[index]);
    }

    AcceptedProposal accepted = acceptProposal(selectedProposal);
    for (auto& note : accepted.committedNotes) {
        note.id = nextNoteId(project);
        std::size_t orderIndex = clip->notes.size();
        auto orderPath = childOrderPath(project, clip->id, orderIndex);
        clip->notes.push_back(note);
        project.relationships.push_back({
            "edge:contains:" + clip->id + ":" + note.id,
            EdgeType::Contains,
            EndpointKind::Clip,
            clip->id,
            EndpointKind::Note,
            note.id,
            orderIndex,
            orderPath,
            "accepted_user_action"
        });
        project.relationships.push_back({
            "edge:proposal:" + note.id,
            EdgeType::DerivedFromProposal,
            EndpointKind::Note,
            note.id,
            EndpointKind::Proposal,
            proposal->id,
            std::nullopt,
            {},
            "accepted_user_action"
        });
    }
    proposal->status = selected.size() == proposal->notes.size()
        ? ProposalStatus::Accepted
        : ProposalStatus::PartiallyAccepted;
    project.commandLog.push_back({
        nextCommandId(project),
        proposal->status == ProposalStatus::Accepted ? "accept_proposal" : "partially_accept_proposal",
        proposal->status == ProposalStatus::Accepted ? "Accepted proposal " + proposal->id : "Partially accepted proposal " + proposal->id
    });
    return accepted;
}

AcceptedProposal acceptProposalIntoProject(ProjectState& project, const std::string& proposalId) {
    Proposal* proposal = findProposal(project, proposalId);
    if (!proposal) {
        throw std::invalid_argument("proposal not found");
    }
    std::vector<std::size_t> noteIndices;
    noteIndices.reserve(proposal->notes.size());
    for (std::size_t index = 0; index < proposal->notes.size(); ++index) {
        noteIndices.push_back(index);
    }
    return acceptProposalNotesIntoProject(project, proposalId, noteIndices);
}

std::string serializeProjectMetadata(const ProjectMetadata& metadata) {
    std::ostringstream stream;
    stream << metadata.schemaVersion << '\n'
           << metadata.projectId.size() << '\n'
           << metadata.projectId << '\n'
           << metadata.title.size() << '\n'
           << metadata.title;
    return stream.str();
}

ProjectMetadata parseProjectMetadata(const std::string& serialized) {
    std::istringstream stream(serialized);
    ProjectMetadata metadata;
    std::getline(stream, metadata.schemaVersion);

    if (metadata.schemaVersion.empty()) {
        throw std::invalid_argument("project metadata missing schemaVersion");
    }
    if (metadata.schemaVersion != "musicgraph-project/v1") {
        throw std::invalid_argument("unsupported project schemaVersion");
    }
    metadata.projectId = readLengthPrefixedField(stream, "projectId");
    metadata.title = readLengthPrefixedField(stream, "title");
    return metadata;
}

Proposal parseProposalJson(const std::string& serialized) {
    JsonValue root = JsonParser(serialized).parse();
    if (root.type != JsonValue::Type::Object) {
        throw std::invalid_argument("proposal JSON root must be an object");
    }

    if (requireJsonString(root, "schemaVersion") != "musicgraph-proposal/v1") {
        throw std::invalid_argument("unsupported proposal schemaVersion");
    }

    Proposal proposal;
    proposal.id = requireJsonString(root, "proposalId");
    proposal.status = parseProposalStatus(requireJsonString(root, "status"));
    proposal.prompt = optionalJsonString(root, "prompt");
    proposal.rationale = optionalJsonString(root, "rationale");
    proposal.catalogEvidence = catalogEvidenceSummaries(root);

    const JsonValue& target = requireObjectField(root, "target");
    if (target.type != JsonValue::Type::Object) {
        throw std::invalid_argument("proposal target must be an object");
    }
    proposal.sectionId = requireJsonString(target, "sectionId");
    proposal.instrumentRole = requireJsonString(target, "instrumentRole");
    proposal.trackId = requireJsonString(target, "trackId");

    auto evidenceIds = catalogEvidenceIds(root);
    const JsonValue& notes = requireObjectField(root, "notes");
    if (notes.type != JsonValue::Type::Array || notes.arrayValue.empty()) {
        throw std::invalid_argument("proposal notes must be a non-empty array");
    }

    proposal.notes.reserve(notes.arrayValue.size());
    for (const auto& item : notes.arrayValue) {
        if (item.type != JsonValue::Type::Object) {
            throw std::invalid_argument("proposal note must be an object");
        }
        NoteEvent note;
        note.id = optionalJsonString(item, "id");
        note.pitch = requireJsonInteger(item, "pitch");
        note.velocity = requireJsonInteger(item, "velocity");
        note.startBeat = requireJsonNumber(item, "startBeat");
        note.durationBeats = requireJsonNumber(item, "durationBeats");
        note.source = optionalJsonString(item, "source");
        if (note.source.empty()) {
            note.source = "pending_proposal";
        }
        note.provenanceIds = evidenceIds;
        appendProposalNoteSourceProvenance(note.provenanceIds, item);
        validateProposalNote(note);
        proposal.notes.push_back(std::move(note));
    }

    return proposal;
}

std::vector<std::string> validateProposalCatalogEvidenceAgainstContextJson(
    const Proposal& proposal,
    const std::string& serializedContext) {
    std::vector<std::string> issues;

    JsonValue root = JsonParser(serializedContext).parse();
    if (root.type != JsonValue::Type::Object) {
        throw std::invalid_argument("proposal context JSON root must be an object");
    }
    const auto index = catalogEvidenceContextIndex(root);
    for (std::size_t evidenceIndex = 0; evidenceIndex < proposal.catalogEvidence.size(); ++evidenceIndex) {
        const auto& evidence = proposal.catalogEvidence[evidenceIndex];
        const auto prefix = "catalogEvidence[" + std::to_string(evidenceIndex) + "]";
        if (!evidence.songId.empty() && index.songIds.find(evidence.songId) == index.songIds.end()) {
            issues.push_back(prefix + ".songId is not present in proposal context catalog evidence");
        }
        if (!evidence.sectionPatternId.empty()) {
            if (index.sectionPatternIds.find(evidence.sectionPatternId) == index.sectionPatternIds.end()) {
                issues.push_back(prefix + ".sectionPatternId is not present in proposal context catalog evidence");
            } else if (!evidence.songId.empty() && index.songIds.find(evidence.songId) != index.songIds.end()) {
                const auto foundSections = index.sectionPatternIdsBySong.find(evidence.songId);
                if (foundSections == index.sectionPatternIdsBySong.end()
                        || foundSections->second.find(evidence.sectionPatternId) == foundSections->second.end()) {
                    issues.push_back(prefix + ".sectionPatternId is not present for catalogEvidence songId");
                }
            }
        }
    }
    for (std::size_t noteIndex = 0; noteIndex < proposal.notes.size(); ++noteIndex) {
        const auto& note = proposal.notes[noteIndex];
        const auto sourcePatternId = provenanceValue(note, "source-catalog-pattern:");
        const auto sourceStartTickToken = provenanceValue(note, "source-catalog-start-tick:");
        const auto prefix = "notes[" + std::to_string(noteIndex) + "]";

        if (sourcePatternId.has_value()
                && index.sourcePatternIds.find(*sourcePatternId) == index.sourcePatternIds.end()) {
            issues.push_back(prefix + ".sourceCatalogPatternId is not present in proposal context catalog note evidence");
        }

        if (sourceStartTickToken.has_value()) {
            const auto sourceStartTick = parseNonNegativeProvenanceNumber(*sourceStartTickToken);
            if (!sourceStartTick.has_value()) {
                issues.push_back(prefix + ".sourceCatalogStartTick is not a non-negative number");
                continue;
            }
            if (sourcePatternId.has_value()
                    && index.sourcePatternIds.find(*sourcePatternId) != index.sourcePatternIds.end()) {
                const auto foundTicks = index.sourceStartTicksByPattern.find(*sourcePatternId);
                if (foundTicks == index.sourceStartTicksByPattern.end()
                        || !containsNumber(foundTicks->second, *sourceStartTick)) {
                    issues.push_back(prefix + ".sourceCatalogStartTick is not present for sourceCatalogPatternId in proposal context catalog note evidence");
                }
            } else if (!containsNumber(index.sourceStartTicks, *sourceStartTick)) {
                issues.push_back(prefix + ".sourceCatalogStartTick is not present in proposal context catalog note evidence");
            }
        }
    }
    return issues;
}

CatalogPreview parseCatalogPreviewJson(const std::string& serialized) {
    JsonValue root = JsonParser(serialized).parse();
    if (root.type != JsonValue::Type::Object) {
        throw std::invalid_argument("catalog JSON root must be an object");
    }

    CatalogPreview preview;
    preview.schemaVersion = optionalJsonString(root, "schemaVersion");
    preview.source = optionalJsonString(root, "source");
    if (preview.source.empty()) {
        preview.source = optionalJsonString(root, "exportPath");
    }

    const JsonValue* summary = optionalObjectField(root, "summary");
    if (summary && summary->type != JsonValue::Type::Object) {
        throw std::invalid_argument("catalog JSON summary must be an object");
    }
    if (summary) {
        preview.summary.songs = optionalJsonIntegerDefault(*summary, "songs");
        preview.summary.sections = optionalJsonIntegerDefault(*summary, "sections");
        preview.summary.patterns = optionalJsonIntegerDefault(*summary, "patterns");
        preview.summary.patternInstances = optionalJsonIntegerDefault(*summary, "patternInstances");
        preview.summary.relationships = optionalJsonIntegerDefault(*summary, "relationships");
        preview.summary.collections = optionalJsonIntegerDefault(*summary, "collections");
    } else if (const JsonValue* cards = optionalObjectField(root, "summaryCards")) {
        if (cards->type != JsonValue::Type::Object) {
            throw std::invalid_argument("catalog JSON summaryCards must be an object");
        }
        preview.summary.songs = optionalJsonIntegerDefault(*cards, "songCount");
        preview.summary.sections = optionalJsonIntegerDefault(*cards, "sectionCount");
        preview.summary.patterns = optionalJsonIntegerDefault(*cards, "patternCount");
        preview.summary.patternInstances = optionalJsonIntegerDefault(*cards, "patternInstanceCount");
        preview.summary.relationships = optionalJsonIntegerDefault(*cards, "relationshipCount");
        preview.summary.collections = optionalJsonIntegerDefault(*cards, "collectionCount");
    }

    const JsonValue* facets = optionalObjectField(root, "facets");
    if (facets && facets->type != JsonValue::Type::Object) {
        throw std::invalid_argument("catalog JSON facets must be an object");
    }
    preview.relationshipTypes = catalogFacetCounts(facets ? optionalObjectField(*facets, "relationshipTypes") : optionalObjectField(root, "relationshipTypeCounts"));
    preview.sectionPurposes = catalogFacetCounts(facets ? optionalObjectField(*facets, "sectionPurposes") : optionalObjectField(root, "sectionPurposeCounts"));
    preview.subsectionFunctions = catalogFacetCounts(facets ? optionalObjectField(*facets, "subsectionFunctions") : optionalObjectField(root, "subsectionFunctionCounts"));
    preview.songs = catalogSongPreviews(optionalObjectField(root, "songs"));
    if (preview.songs.empty()) {
        preview.songs = catalogSongPreviews(optionalObjectField(root, "items"));
    }
    if (preview.summary.songs == 0 && !preview.songs.empty()) {
        preview.summary.songs = static_cast<int>(preview.songs.size());
    }
    if (preview.summary.sections == 0) {
        for (const auto& count : preview.sectionPurposes) {
            preview.summary.sections += count.count;
        }
    }
    if (preview.summary.sections == 0) {
        for (const auto& song : preview.songs) {
            preview.summary.sections += song.sections > 0
                ? song.sections
                : static_cast<int>(song.sectionPlans.size());
        }
    }

    return preview;
}

InstrumentCatalogPreview parseInstrumentCatalogJson(const std::string& serialized) {
    JsonValue root = JsonParser(serialized).parse();
    if (root.type != JsonValue::Type::Object) {
        throw std::invalid_argument("instrument catalog root must be an object");
    }
    if (requireJsonString(root, "schemaVersion") != "musicgraph-instrument-catalog/v1") {
        throw std::invalid_argument("unsupported instrument catalog schemaVersion");
    }

    InstrumentCatalogPreview preview;
    preview.schemaVersion = "musicgraph-instrument-catalog/v1";

    const auto* sourceRoots = optionalObjectField(root, "sourceRoots");
    if (sourceRoots) {
        if (sourceRoots->type != JsonValue::Type::Object) {
            throw std::invalid_argument("instrument catalog sourceRoots must be an object");
        }
        preview.vst3Roots = optionalJsonStringArray(*sourceRoots, "vst3");
        preview.sf2Roots = optionalJsonStringArray(*sourceRoots, "sf2");
    }

    const auto& summary = requireObjectField(root, "summary");
    if (summary.type != JsonValue::Type::Object) {
        throw std::invalid_argument("instrument catalog summary must be an object");
    }
    preview.summary.total = optionalJsonIntegerDefault(summary, "total");
    preview.summary.builtin = optionalJsonIntegerDefault(summary, "builtin");
    preview.summary.vst3 = optionalJsonIntegerDefault(summary, "vst3");
    preview.summary.sf2 = optionalJsonIntegerDefault(summary, "sf2");
    preview.instruments = instrumentCatalogItems(optionalObjectField(root, "instruments"));

    int builtin = 0;
    int vst3 = 0;
    int sf2 = 0;
    for (const auto& instrument : preview.instruments) {
        if (instrument.kind == "builtin") {
            ++builtin;
        } else if (instrument.kind == "vst3") {
            ++vst3;
        } else if (instrument.kind == "sf2") {
            ++sf2;
        }
    }
    if (preview.summary.total != static_cast<int>(preview.instruments.size())
        || preview.summary.builtin != builtin
        || preview.summary.vst3 != vst3
        || preview.summary.sf2 != sf2) {
        throw std::invalid_argument("instrument catalog summary does not match instruments");
    }

    return preview;
}

ProjectState parseProjectGraphJson(const std::string& serialized) {
    JsonValue root = JsonParser(serialized).parse();
    if (root.type != JsonValue::Type::Object) {
        throw std::invalid_argument("project JSON root must be an object");
    }
    if (requireJsonString(root, "schemaVersion") != "musicgraph-project/v1") {
        throw std::invalid_argument("unsupported project schemaVersion");
    }

    ProjectState project;
    project.metadata.schemaVersion = "musicgraph-project/v1";
    project.metadata.projectId = requireJsonString(root, "projectId");
    project.metadata.title = optionalJsonString(root, "title");

    forEachJsonArray(root, "tempoMap", [&](const JsonValue& item) {
        project.tempoMap.push_back({
            requireJsonNumber(item, "beat"),
            requireJsonNumber(item, "bpm"),
        });
    });
    forEachJsonArray(root, "timeSignatureMap", [&](const JsonValue& item) {
        project.timeSignatureMap.push_back({
            requireJsonNumber(item, "beat"),
            requireJsonInteger(item, "numerator"),
            requireJsonInteger(item, "denominator"),
        });
    });
    forEachJsonArray(root, "keyMap", [&](const JsonValue& item) {
        project.keyMap.push_back({
            requireJsonNumber(item, "beat"),
            requireJsonString(item, "root"),
            requireJsonString(item, "mode"),
        });
    });
    ensureDefaultTiming(project);

    const auto& songStructure = requireObjectField(root, "songStructure");
    if (songStructure.type != JsonValue::Type::Object) {
        throw std::invalid_argument("project JSON songStructure must be an object");
    }
    const auto& rootNode = requireObjectField(songStructure, "rootNode");
    if (rootNode.type != JsonValue::Type::Object) {
        throw std::invalid_argument("project JSON rootNode must be an object");
    }
    if (requireJsonString(rootNode, "kind") != "complete_song") {
        throw std::invalid_argument("project JSON rootNode.kind must be complete_song");
    }
    project.completeSongId = requireJsonString(rootNode, "id");

    forEachJsonArray(root, "catalogSources", [&](const JsonValue& item) {
        project.catalogSources.push_back({
            requireJsonString(item, "id"),
            requireJsonString(item, "path"),
            optionalJsonString(item, "schemaVersion"),
        });
    });

    forEachJsonArray(root, "rawPerformanceEvents", [&](const JsonValue& item) {
        project.rawPerformanceEvents.push_back({
            requireJsonString(item, "id"),
            requireJsonString(item, "type"),
            requireJsonNumber(item, "beat"),
            requireJsonInteger(item, "pitch"),
            requireJsonInteger(item, "velocity"),
        });
    });

    forEachJsonArray(root, "sections", [&](const JsonValue& item) {
        const auto sectionId = requireJsonString(item, "id");
        const auto loopPolicy = optionalJsonString(item, "loopPolicy");
        project.sections.push_back({
            sectionId,
            optionalJsonString(item, "name"),
            optionalJsonString(item, "purpose"),
            projectLoopRange(item),
            loopPolicy.empty() ? "loop" : loopPolicy,
        });
        if (const auto* manifest = optionalObjectField(item, "assetManifest")) {
            if (manifest->type != JsonValue::Type::Object) {
                throw std::invalid_argument("project JSON section assetManifest must be an object");
            }
            auto roleAssets = projectSectionAssetRequirements(*manifest);
            if (!roleAssets.empty()) {
                project.sectionAssetManifests.push_back({sectionId, std::move(roleAssets)});
            }
        }
    });

    forEachJsonArray(root, "subsectionSkeletons", [&](const JsonValue& item) {
        project.subsectionSkeletons.push_back({
            requireJsonString(item, "id"),
            requireJsonString(item, "sectionId"),
            optionalJsonString(item, "function"),
        });
    });

    forEachJsonArray(root, "instrumentRoleTracks", [&](const JsonValue& item) {
        project.tracks.push_back({
            requireJsonString(item, "id"),
            requireJsonString(item, "sectionId"),
            optionalJsonString(item, "role"),
            optionalJsonString(item, "instrumentSlotId"),
            optionalJsonBool(item, "muted", false),
            optionalJsonBool(item, "soloed", false),
            optionalJsonBool(item, "recordArmed", true),
        });
    });

    forEachJsonArray(root, "clips", [&](const JsonValue& item) {
        project.clips.push_back({
            requireJsonString(item, "id"),
            requireJsonString(item, "sectionId"),
            requireJsonString(item, "trackId"),
            projectNoteEvents(item),
            {},
        });
    });

    forEachJsonArray(root, "canonicalPatterns", [&](const JsonValue& item) {
        project.canonicalPatterns.push_back({
            requireJsonString(item, "id"),
            optionalJsonString(item, "name"),
            optionalJsonString(item, "instrumentRole"),
            optionalJsonString(item, "sourceCatalogId"),
        });
    });

    forEachJsonArray(root, "patternInstances", [&](const JsonValue& item) {
        project.patternInstances.push_back({
            requireJsonString(item, "id"),
            requireJsonString(item, "canonicalPatternId"),
            parseMaterialRole(optionalJsonString(item, "materialRole").empty() ? "new_material" : optionalJsonString(item, "materialRole")),
            optionalJsonSizeArray(item, "orderPath"),
        });
    });

    forEachJsonArray(root, "patternCollections", [&](const JsonValue& item) {
        project.patternCollections.push_back({
            requireJsonString(item, "id"),
            optionalJsonString(item, "name"),
        });
    });

    forEachJsonArray(root, "sectionFamilies", [&](const JsonValue& item) {
        project.sectionFamilies.push_back({
            requireJsonString(item, "id"),
            optionalJsonString(item, "name"),
            optionalJsonString(item, "purpose"),
            optionalJsonString(item, "mode"),
        });
    });

    forEachJsonArray(root, "variationFamilies", [&](const JsonValue& item) {
        project.variationFamilies.push_back({
            requireJsonString(item, "id"),
            optionalJsonString(item, "name"),
            optionalJsonString(item, "variationType"),
        });
    });

    forEachJsonArray(root, "callResponseGroups", [&](const JsonValue& item) {
        project.callResponseGroups.push_back({
            requireJsonString(item, "id"),
            optionalJsonString(item, "name"),
        });
    });

    forEachJsonArray(root, "relationships", [&](const JsonValue& item) {
        project.relationships.push_back(projectRelationshipEdge(item));
    });

    return project;
}

std::string serializeProposalContextJson(const ProjectState& project, const std::string& prompt,
    const std::string& sectionId, const std::string& trackId) {
    CatalogPreview emptyCatalog;
    return serializeProposalContextJson(project, prompt, sectionId, trackId, emptyCatalog);
}

std::string serializeProposalContextJson(const ProjectState& project, const std::string& prompt,
    const std::string& sectionId, const std::string& trackId, const CatalogPreview& catalog) {
    if (prompt.empty()) {
        throw std::invalid_argument("proposal context prompt is required");
    }
    const Section* section = findSection(project, sectionId);
    if (!section) {
        throw std::invalid_argument("proposal context section not found");
    }
    const InstrumentRoleTrack* track = findTrack(project, trackId);
    if (!track) {
        throw std::invalid_argument("proposal context track not found");
    }
    if (track->sectionId != sectionId) {
        throw std::invalid_argument("proposal context track is not in target section");
    }
    const auto* assetManifest = findSectionAssetManifest(project, sectionId);
    const auto musicalQuery = currentTrackMusicalQuery(project, sectionId, trackId);

    std::vector<std::string> rootChildEdgeIds;
    for (const auto& edge : project.relationships) {
        if (edge.type == EdgeType::Contains
            && edge.sourceKind == EndpointKind::CompleteSong
            && edge.sourceId == project.completeSongId) {
            rootChildEdgeIds.push_back(edge.id);
        }
    }

    std::ostringstream stream;
    stream << '{';
    writeJsonStringField(stream, "schemaVersion", "musicgraph-proposal-context/v1");
    stream << ',';

    writeJsonString(stream, "request");
    stream << ":{";
    writeJsonStringField(stream, "prompt", prompt);
    stream << ',';
    writeJsonStringField(stream, "sectionId", sectionId);
    stream << ',';
    writeJsonStringField(stream, "trackId", trackId);
    stream << ',';
    writeJsonStringField(stream, "instrumentRole", track->role);
    stream << "},";

    writeJsonString(stream, "currentSection");
    stream << ":{";
    writeJsonStringField(stream, "id", section->id);
    stream << ',';
    writeJsonStringField(stream, "name", section->name);
    stream << ',';
    writeJsonStringField(stream, "purpose", section->purpose);
    stream << ',';
    writeJsonStringField(stream, "loopPolicy", section->loopPolicy);
    stream << ',';
    auto sectionInspection = inspectProjectGraph(project, sectionId, trackId);
    writeJsonStringField(stream, "sectionFamilyId", sectionInspection.currentSectionFamilyId);
    stream << ',';
    writeJsonStringField(stream, "sectionFamilyName", sectionInspection.currentSectionFamilyName);
    stream << ',';
    writeJsonStringField(stream, "sectionFamilyMode", sectionInspection.currentSectionFamilyMode);
    stream << ',';
    writeJsonString(stream, "assetManifest");
    stream << ":{";
    writeJsonString(stream, "roleAssets");
    stream << ":[";
    if (assetManifest) {
        for (std::size_t i = 0; i < assetManifest->roleAssets.size(); ++i) {
            if (i) {
                stream << ',';
            }
            const auto& asset = assetManifest->roleAssets[i];
            stream << '{';
            writeJsonStringField(stream, "trackId", asset.trackId);
            stream << ',';
            writeJsonStringField(stream, "role", asset.role);
            stream << ',';
            writeJsonStringField(stream, "label", asset.label);
            stream << ',';
            writeJsonBoolField(stream, "required", asset.required);
            stream << '}';
        }
    }
    stream << "]},";
    writeJsonString(stream, "loop");
    stream << ":{";
    writeJsonNumberField(stream, "startBeat", section->loop.startBeat);
    stream << ',';
    writeJsonNumberField(stream, "endBeat", section->loop.endBeat);
    stream << "}},";

    writeJsonString(stream, "targetTrack");
    stream << ":{";
    writeJsonStringField(stream, "id", track->id);
    stream << ',';
    writeJsonStringField(stream, "sectionId", track->sectionId);
    stream << ',';
    writeJsonStringField(stream, "role", track->role);
    stream << ',';
    writeJsonStringField(stream, "instrumentSlotId", track->instrumentSlotId);
    stream << ',';
    writeJsonBoolField(stream, "muted", track->muted);
    stream << ',';
    writeJsonBoolField(stream, "soloed", track->soloed);
    stream << ',';
    writeJsonBoolField(stream, "recordArmed", track->recordArmed);
    stream << "},";

    writeJsonString(stream, "projectTiming");
    stream << ":{";
    writeJsonString(stream, "tempoMap");
    stream << ":[";
    for (std::size_t i = 0; i < project.tempoMap.size(); ++i) {
        if (i) {
            stream << ',';
        }
        stream << '{';
        writeJsonNumberField(stream, "beat", project.tempoMap[i].beat);
        stream << ',';
        writeJsonNumberField(stream, "bpm", project.tempoMap[i].bpm);
        stream << '}';
    }
    stream << "],";
    writeJsonString(stream, "timeSignatureMap");
    stream << ":[";
    for (std::size_t i = 0; i < project.timeSignatureMap.size(); ++i) {
        if (i) {
            stream << ',';
        }
        stream << '{';
        writeJsonNumberField(stream, "beat", project.timeSignatureMap[i].beat);
        stream << ',';
        writeJsonNumberField(stream, "numerator", project.timeSignatureMap[i].numerator);
        stream << ',';
        writeJsonNumberField(stream, "denominator", project.timeSignatureMap[i].denominator);
        stream << '}';
    }
    stream << "],";
    writeJsonString(stream, "keyMap");
    stream << ":[";
    for (std::size_t i = 0; i < project.keyMap.size(); ++i) {
        if (i) {
            stream << ',';
        }
        stream << '{';
        writeJsonNumberField(stream, "beat", project.keyMap[i].beat);
        stream << ',';
        writeJsonStringField(stream, "root", project.keyMap[i].root);
        stream << ',';
        writeJsonStringField(stream, "mode", project.keyMap[i].mode);
        stream << '}';
    }
    stream << "]},";

    writeJsonString(stream, "graph");
    stream << ":{";
    writeJsonString(stream, "rootNode");
    stream << ":{";
    writeJsonStringField(stream, "id", project.completeSongId);
    stream << ',';
    writeJsonStringField(stream, "kind", "complete_song");
    stream << ',';
    writeJsonStringArrayField(stream, "childEdgeIds", rootChildEdgeIds);
    stream << "},";

    writeJsonString(stream, "subsectionSkeletons");
    stream << ':';
    stream << '[';
    for (std::size_t i = 0; i < project.subsectionSkeletons.size(); ++i) {
        const auto& skeleton = project.subsectionSkeletons[i];
        if (i) {
            stream << ',';
        }
        stream << '{';
        writeJsonStringField(stream, "id", skeleton.id);
        stream << ',';
        writeJsonStringField(stream, "sectionId", skeleton.sectionId);
        stream << ',';
        writeJsonStringField(stream, "function", skeleton.function);
        stream << '}';
    }
    stream << "],";

    writeJsonString(stream, "instrumentRoleTracks");
    stream << ':';
    stream << '[';
    for (std::size_t i = 0; i < project.tracks.size(); ++i) {
        const auto& track = project.tracks[i];
        if (i) {
            stream << ',';
        }
        stream << '{';
        writeJsonStringField(stream, "id", track.id);
        stream << ',';
        writeJsonStringField(stream, "sectionId", track.sectionId);
        stream << ',';
        writeJsonStringField(stream, "role", track.role);
        stream << ',';
        writeJsonStringField(stream, "instrumentSlotId", track.instrumentSlotId);
        stream << ',';
        writeJsonBoolField(stream, "muted", track.muted);
        stream << ',';
        writeJsonBoolField(stream, "soloed", track.soloed);
        stream << ',';
        writeJsonBoolField(stream, "recordArmed", track.recordArmed);
        stream << '}';
    }
    stream << "],";

    writeJsonString(stream, "clips");
    stream << ':';
    stream << '[';
    for (std::size_t i = 0; i < project.clips.size(); ++i) {
        const auto& clip = project.clips[i];
        if (i) {
            stream << ',';
        }
        stream << '{';
        writeJsonStringField(stream, "id", clip.id);
        stream << ',';
        writeJsonStringField(stream, "sectionId", clip.sectionId);
        stream << ',';
        writeJsonStringField(stream, "trackId", clip.trackId);
        stream << ',';
        writeJsonString(stream, "notes");
        stream << ':';
        stream << '[';
        for (std::size_t j = 0; j < clip.notes.size(); ++j) {
            const auto& note = clip.notes[j];
            if (j) {
                stream << ',';
            }
            stream << '{';
            writeJsonStringField(stream, "id", note.id);
            stream << ',';
            writeJsonNumberField(stream, "pitch", note.pitch);
            stream << ',';
            writeJsonNumberField(stream, "velocity", note.velocity);
            stream << ',';
            writeJsonNumberField(stream, "startBeat", note.startBeat);
            stream << ',';
            writeJsonNumberField(stream, "durationBeats", note.durationBeats);
            stream << '}';
        }
        stream << "]}";
    }
    stream << "],";

    writeJsonString(stream, "canonicalPatterns");
    stream << ':';
    stream << '[';
    for (std::size_t i = 0; i < project.canonicalPatterns.size(); ++i) {
        const auto& pattern = project.canonicalPatterns[i];
        if (i) {
            stream << ',';
        }
        stream << '{';
        writeJsonStringField(stream, "id", pattern.id);
        stream << ',';
        writeJsonStringField(stream, "name", pattern.name);
        stream << ',';
        writeJsonStringField(stream, "instrumentRole", pattern.instrumentRole);
        stream << ',';
        writeJsonStringField(stream, "sourceCatalogId", pattern.sourceCatalogId);
        stream << '}';
    }
    stream << "],";

    writeJsonString(stream, "patternInstances");
    stream << ':';
    stream << '[';
    for (std::size_t i = 0; i < project.patternInstances.size(); ++i) {
        const auto& instance = project.patternInstances[i];
        if (i) {
            stream << ',';
        }
        stream << '{';
        writeJsonStringField(stream, "id", instance.id);
        stream << ',';
        writeJsonStringField(stream, "canonicalPatternId", instance.canonicalPatternId);
        stream << ',';
        writeJsonStringField(stream, "materialRole", toString(instance.materialRole));
        stream << ',';
        writeJsonSizeArrayField(stream, "orderPath", instance.orderPath);
        stream << '}';
    }
    stream << "],";

    writeJsonString(stream, "patternCollections");
    stream << ':';
    stream << '[';
    for (std::size_t i = 0; i < project.patternCollections.size(); ++i) {
        const auto& collection = project.patternCollections[i];
        if (i) {
            stream << ',';
        }
        stream << '{';
        writeJsonStringField(stream, "id", collection.id);
        stream << ',';
        writeJsonStringField(stream, "name", collection.name);
        stream << '}';
    }
    stream << "],";

    writeJsonString(stream, "sectionFamilies");
    stream << ':';
    stream << '[';
    for (std::size_t i = 0; i < project.sectionFamilies.size(); ++i) {
        const auto& family = project.sectionFamilies[i];
        if (i) {
            stream << ',';
        }
        stream << '{';
        writeJsonStringField(stream, "id", family.id);
        stream << ',';
        writeJsonStringField(stream, "name", family.name);
        stream << ',';
        writeJsonStringField(stream, "purpose", family.purpose);
        stream << ',';
        writeJsonStringField(stream, "mode", family.mode);
        stream << '}';
    }
    stream << "],";

    writeJsonString(stream, "variationFamilies");
    stream << ':';
    stream << '[';
    for (std::size_t i = 0; i < project.variationFamilies.size(); ++i) {
        const auto& family = project.variationFamilies[i];
        if (i) {
            stream << ',';
        }
        stream << '{';
        writeJsonStringField(stream, "id", family.id);
        stream << ',';
        writeJsonStringField(stream, "name", family.name);
        stream << ',';
        writeJsonStringField(stream, "variationType", family.variationType);
        stream << '}';
    }
    stream << "],";

    writeJsonString(stream, "callResponseGroups");
    stream << ':';
    stream << '[';
    for (std::size_t i = 0; i < project.callResponseGroups.size(); ++i) {
        const auto& group = project.callResponseGroups[i];
        if (i) {
            stream << ',';
        }
        stream << '{';
        writeJsonStringField(stream, "id", group.id);
        stream << ',';
        writeJsonStringField(stream, "name", group.name);
        stream << '}';
    }
    stream << "],";

    writeJsonString(stream, "relationships");
    stream << ':';
    stream << '[';
    for (std::size_t i = 0; i < project.relationships.size(); ++i) {
        const auto& edge = project.relationships[i];
        if (i) {
            stream << ',';
        }
        stream << '{';
        writeJsonStringField(stream, "id", edge.id);
        stream << ',';
        writeJsonStringField(stream, "type", toString(edge.type));
        stream << ',';
        writeJsonStringField(stream, "sourceKind", toString(edge.sourceKind));
        stream << ',';
        writeJsonStringField(stream, "sourceId", edge.sourceId);
        stream << ',';
        writeJsonStringField(stream, "targetKind", toString(edge.targetKind));
        stream << ',';
        writeJsonStringField(stream, "targetId", edge.targetId);
        stream << ',';
        writeJsonString(stream, "orderIndex");
        stream << ':';
        if (edge.orderIndex) {
            stream << *edge.orderIndex;
        } else {
            stream << "null";
        }
        stream << ',';
        writeJsonSizeArrayField(stream, "orderPath", edge.orderPath);
        stream << ',';
        writeJsonStringField(stream, "evidence", edge.evidence);
        stream << '}';
    }
    stream << "],";

    auto inspection = sectionInspection;
    writeJsonString(stream, "inspection");
    stream << ":{";
    writeJsonNumberField(stream, "sectionCount", inspection.sectionCount);
    stream << ',';
    writeJsonNumberField(stream, "subsectionSkeletonCount", inspection.subsectionSkeletonCount);
    stream << ',';
    writeJsonNumberField(stream, "trackCount", inspection.trackCount);
    stream << ',';
    writeJsonNumberField(stream, "clipCount", inspection.clipCount);
    stream << ',';
    writeJsonNumberField(stream, "noteCount", inspection.noteCount);
    stream << ',';
    writeJsonNumberField(stream, "canonicalPatternCount", inspection.canonicalPatternCount);
    stream << ',';
    writeJsonNumberField(stream, "patternInstanceCount", inspection.patternInstanceCount);
    stream << ',';
    writeJsonNumberField(stream, "patternCollectionCount", inspection.patternCollectionCount);
    stream << ',';
    writeJsonNumberField(stream, "sectionFamilyCount", inspection.sectionFamilyCount);
    stream << ',';
    writeJsonNumberField(stream, "variationFamilyCount", inspection.variationFamilyCount);
    stream << ',';
    writeJsonNumberField(stream, "callResponseGroupCount", inspection.callResponseGroupCount);
    stream << ',';
    writeJsonNumberField(stream, "proposalCount", inspection.proposalCount);
    stream << ',';
    writeJsonString(stream, "lineageCounts");
    stream << ":{";
    writeJsonNumberField(stream, "contains", inspection.containsEdgeCount);
    stream << ',';
    writeJsonNumberField(stream, "repetition_of", inspection.repetitionEdgeCount);
    stream << ',';
    writeJsonNumberField(stream, "variation_of", inspection.variationEdgeCount);
    stream << ',';
    writeJsonNumberField(stream, "rhythmic_variation_of", inspection.rhythmicVariationEdgeCount);
    stream << ',';
    writeJsonNumberField(stream, "simplification_of", inspection.simplificationEdgeCount);
    stream << ',';
    writeJsonNumberField(stream, "imported_from", inspection.importedFromEdgeCount);
    stream << ',';
    writeJsonNumberField(stream, "derived_from_proposal", inspection.proposalProvenanceEdgeCount);
    stream << "},";
    writeJsonString(stream, "currentSection");
    stream << ":{";
    writeJsonStringField(stream, "id", inspection.currentSectionId);
    stream << ',';
    writeJsonStringField(stream, "name", inspection.currentSectionName);
    stream << ',';
    writeJsonStringField(stream, "purpose", inspection.currentSectionPurpose);
    stream << ',';
    writeJsonStringField(stream, "loopPolicy", inspection.currentSectionLoopPolicy);
    stream << ',';
    writeJsonStringField(stream, "sectionFamilyId", inspection.currentSectionFamilyId);
    stream << ',';
    writeJsonStringField(stream, "sectionFamilyName", inspection.currentSectionFamilyName);
    stream << ',';
    writeJsonStringField(stream, "sectionFamilyMode", inspection.currentSectionFamilyMode);
    stream << ',';
    writeJsonNumberField(stream, "assetCount", inspection.currentSectionAssetCount);
    stream << ',';
    writeJsonNumberField(stream, "subsectionSkeletonCount", inspection.currentSectionSkeletonCount);
    stream << ',';
    writeJsonNumberField(stream, "trackCount", inspection.currentSectionTrackCount);
    stream << ',';
    writeJsonNumberField(stream, "clipCount", inspection.currentSectionClipCount);
    stream << ',';
    writeJsonNumberField(stream, "noteCount", inspection.currentSectionNoteCount);
    stream << ',';
    writeJsonNumberField(stream, "patternInstanceCount", inspection.currentSectionPatternInstanceCount);
    stream << "},";
    writeJsonString(stream, "currentTrack");
    stream << ":{";
    writeJsonStringField(stream, "id", inspection.currentTrackId);
    stream << ',';
    writeJsonStringField(stream, "role", inspection.currentTrackRole);
    stream << ',';
    writeJsonStringField(stream, "subsectionSkeletonId", inspection.currentTrackSubsectionSkeletonId);
    stream << ',';
    writeJsonStringField(stream, "subsectionSkeletonFunction", inspection.currentTrackSubsectionSkeletonFunction);
    stream << ',';
    writeJsonNumberField(stream, "noteCount", inspection.currentTrackNoteCount);
    stream << ',';
    writeJsonNumberField(stream, "patternInstanceCount", inspection.currentTrackPatternInstanceCount);
    stream << ',';
    writeJsonStringArrayField(stream, "canonicalPatternIds", inspection.currentTrackCanonicalPatternIds);
    stream << ',';
    writeJsonString(stream, "variationFamilies");
    stream << ":[";
    for (std::size_t i = 0; i < inspection.currentTrackVariationFamilies.size(); ++i) {
        if (i) {
            stream << ',';
        }
        const auto& family = inspection.currentTrackVariationFamilies[i];
        stream << '{';
        writeJsonStringField(stream, "id", family.id);
        stream << ',';
        writeJsonStringField(stream, "name", family.name);
        stream << ',';
        writeJsonStringField(stream, "variationType", family.variationType);
        stream << '}';
    }
    stream << ']';
    stream << ',';
    writeJsonString(stream, "patternCollections");
    stream << ":[";
    for (std::size_t i = 0; i < inspection.currentTrackPatternCollections.size(); ++i) {
        if (i) {
            stream << ',';
        }
        const auto& collection = inspection.currentTrackPatternCollections[i];
        stream << '{';
        writeJsonStringField(stream, "id", collection.id);
        stream << ',';
        writeJsonStringField(stream, "name", collection.name);
        stream << '}';
    }
    stream << ']';
    stream << ',';
    writeJsonString(stream, "callResponseGroups");
    stream << ":[";
    for (std::size_t i = 0; i < inspection.currentTrackCallResponseGroups.size(); ++i) {
        if (i) {
            stream << ',';
        }
        const auto& group = inspection.currentTrackCallResponseGroups[i];
        stream << '{';
        writeJsonStringField(stream, "id", group.id);
        stream << ',';
        writeJsonStringField(stream, "name", group.name);
        stream << '}';
    }
    stream << ']';
    stream << "}},";
    writeProposalContextPrimitiveInventory(stream, project, inspection);
    stream << ',';
    writeProposalContextGenerationPipeline(stream, project);
    stream << ',';
    writeJsonString(stream, "recursiveDecomposition");
    stream << ':';
    writeRecursiveDecompositionNode(stream, project, EndpointKind::CompleteSong, project.completeSongId, 0);
    stream << "},";

    writeJsonString(stream, "catalog");
    stream << ":{";
    writeJsonString(stream, "sources");
    stream << ':';
    stream << '[';
    for (std::size_t i = 0; i < project.catalogSources.size(); ++i) {
        const auto& source = project.catalogSources[i];
        if (i) {
            stream << ',';
        }
        stream << '{';
        writeJsonStringField(stream, "id", source.id);
        stream << ',';
        writeJsonStringField(stream, "path", source.path);
        stream << ',';
        writeJsonStringField(stream, "schemaVersion", source.schemaVersion);
        stream << '}';
    }
    stream << "],";
    writeJsonString(stream, "summary");
    stream << ":{";
    writeJsonNumberField(stream, "songs", catalog.summary.songs);
    stream << ',';
    writeJsonNumberField(stream, "sections", catalog.summary.sections);
    stream << ',';
    writeJsonNumberField(stream, "patterns", catalog.summary.patterns);
    stream << ',';
    writeJsonNumberField(stream, "patternInstances", catalog.summary.patternInstances);
    stream << ',';
    writeJsonNumberField(stream, "relationships", catalog.summary.relationships);
    stream << ',';
    writeJsonNumberField(stream, "collections", catalog.summary.collections);
    stream << "},";
    writeJsonString(stream, "facets");
    stream << ":{";
    writeJsonString(stream, "relationshipTypes");
    stream << ':';
    writeJsonFacetCounts(stream, catalog.relationshipTypes);
    stream << ',';
    writeJsonString(stream, "sectionPurposes");
    stream << ':';
    writeJsonFacetCounts(stream, catalog.sectionPurposes);
    stream << ',';
    writeJsonString(stream, "subsectionFunctions");
    stream << ':';
    writeJsonFacetCounts(stream, catalog.subsectionFunctions);
    stream << "},";
    writeJsonString(stream, "musicalQuery");
    stream << ':';
    writeProposalContextMusicalQuery(stream, musicalQuery);
    stream << ',';
    writeJsonString(stream, "relevanceHints");
    stream << ':';
    stream << '[';
    std::size_t hintCount = std::min<std::size_t>(catalog.songs.size(), 3);
    for (std::size_t i = 0; i < hintCount; ++i) {
        if (i) {
            stream << ',';
        }
        const auto& song = catalog.songs[i];
        auto matchingSections = matchingCatalogSections(song, track->role, section->purpose, 3);
        stream << '{';
        writeJsonStringField(stream, "songId", song.songId);
        stream << ',';
        writeJsonStringField(stream, "label", song.label);
        stream << ',';
        std::string reason = "candidate source for " + track->role + " proposal";
        if (!section->purpose.empty()) {
            reason += " in " + section->purpose + " section context";
        }
        writeJsonStringField(stream, "reason", reason);
        stream << ',';
        writeJsonNumberField(stream, "sections", song.sections);
        stream << ',';
        writeJsonNumberField(stream, "patterns", song.patterns);
        stream << ',';
        writeJsonNumberField(stream, "relationships", song.relationships);
        stream << ',';
        writeJsonNumberField(stream, "collections", song.collections);
        stream << ',';
        writeJsonString(stream, "matchingSections");
        stream << ":[";
        for (std::size_t j = 0; j < matchingSections.size(); ++j) {
            if (j) {
                stream << ',';
            }
            writeCatalogSectionPreview(stream, matchingSections[j]);
        }
        stream << ']';
        stream << '}';
    }
    stream << "],";
    writeJsonString(stream, "detailEvidence");
    stream << ':';
    writeCatalogDetailEvidence(stream, catalog, track->role, section->purpose);
    stream << "}}";
    std::string payload = stream.str();
    JsonParser(payload).parse();
    return payload;
}

std::vector<std::uint8_t> exportProjectToMidiFile(const ProjectState& project, int ticksPerQuarter) {
    if (ticksPerQuarter <= 0 || ticksPerQuarter > 32767) {
        throw std::invalid_argument("MIDI export ticksPerQuarter must be 1..32767");
    }

    std::vector<std::vector<std::uint8_t>> tracks;

    std::vector<MidiTrackEvent> tempoEvents;
    MidiTrackEvent name;
    name.tick = 0;
    name.order = 0;
    appendMidiMetaText(name.bytes, 0x03, project.metadata.title.empty() ? "MusicGraphDAW" : project.metadata.title);
    tempoEvents.push_back(std::move(name));

    MidiTrackEvent tempo;
    tempo.tick = 0;
    tempo.order = 1;
    tempo.bytes = midiTempoBytes(project.tempoMap.empty() ? 120.0 : project.tempoMap.front().bpm);
    tempoEvents.push_back(tempo);
    for (std::size_t i = 1; i < project.tempoMap.size(); ++i) {
        MidiTrackEvent tempoChange;
        tempoChange.tick = beatToMidiTick(project.tempoMap[i].beat, ticksPerQuarter);
        tempoChange.order = 1;
        tempoChange.bytes = midiTempoBytes(project.tempoMap[i].bpm);
        tempoEvents.push_back(std::move(tempoChange));
    }

    MidiTrackEvent timeSignature;
    timeSignature.tick = 0;
    timeSignature.order = 2;
    const auto firstSignature = project.timeSignatureMap.empty()
        ? TimeSignatureMapEntry{0.0, 4, 4}
        : project.timeSignatureMap.front();
    timeSignature.bytes = {
        0xff,
        0x58,
        0x04,
        static_cast<std::uint8_t>(firstSignature.numerator),
        midiDenominatorPower(firstSignature.denominator),
        0x18,
        0x08
    };
    tempoEvents.push_back(timeSignature);
    for (std::size_t i = 1; i < project.timeSignatureMap.size(); ++i) {
        MidiTrackEvent signatureChange;
        signatureChange.tick = beatToMidiTick(project.timeSignatureMap[i].beat, ticksPerQuarter);
        signatureChange.order = 2;
        signatureChange.bytes = {
            0xff,
            0x58,
            0x04,
            static_cast<std::uint8_t>(project.timeSignatureMap[i].numerator),
            midiDenominatorPower(project.timeSignatureMap[i].denominator),
            0x18,
            0x08
        };
        tempoEvents.push_back(std::move(signatureChange));
    }
    if (!project.keyMap.empty()) {
        for (const auto& key : project.keyMap) {
            if (auto fifths = midiKeyFifths(key)) {
                MidiTrackEvent keySignature;
                keySignature.tick = beatToMidiTick(key.beat, ticksPerQuarter);
                keySignature.order = 3;
                keySignature.bytes = {
                    0xff,
                    0x59,
                    0x02,
                    static_cast<std::uint8_t>(*fifths),
                    static_cast<std::uint8_t>(normalizedKeyMode(key.mode) == "minor" ? 1 : 0)
                };
                tempoEvents.push_back(std::move(keySignature));
            }
        }
    }
    tracks.push_back(buildMidiTrack(std::move(tempoEvents)));

    std::size_t trackIndex = 0;
    for (const auto& roleTrack : project.tracks) {
        std::vector<MidiTrackEvent> events;

        MidiTrackEvent trackName;
        trackName.tick = 0;
        trackName.order = 0;
        std::string label = roleTrack.role.empty() ? roleTrack.id : roleTrack.role + " " + roleTrack.id;
        appendMidiMetaText(trackName.bytes, 0x03, label);
        events.push_back(std::move(trackName));

        std::uint8_t channel = static_cast<std::uint8_t>(trackIndex % 16);
        for (const auto& clip : project.clips) {
            if (clip.trackId != roleTrack.id) {
                continue;
            }
            for (const auto& note : playableClipNotes(clip)) {
                if (note.pitch < 0 || note.pitch > 127 || note.velocity < 1 || note.velocity > 127) {
                    throw std::invalid_argument("MIDI export note pitch/velocity is outside 0..127");
                }
                if (note.durationBeats <= 0.0) {
                    throw std::invalid_argument("MIDI export note duration must be positive");
                }

                std::uint32_t startTick = beatToMidiTick(note.startBeat, ticksPerQuarter);
                std::uint32_t endTick = beatToMidiTick(note.startBeat + note.durationBeats, ticksPerQuarter);
                if (endTick <= startTick) {
                    endTick = startTick + 1;
                }

                MidiTrackEvent noteOff;
                noteOff.tick = endTick;
                noteOff.order = 1;
                noteOff.pitch = note.pitch;
                noteOff.bytes = {
                    static_cast<std::uint8_t>(0x80 | channel),
                    static_cast<std::uint8_t>(note.pitch),
                    0x00
                };
                events.push_back(std::move(noteOff));

                MidiTrackEvent noteOn;
                noteOn.tick = startTick;
                noteOn.order = 2;
                noteOn.pitch = note.pitch;
                noteOn.bytes = {
                    static_cast<std::uint8_t>(0x90 | channel),
                    static_cast<std::uint8_t>(note.pitch),
                    static_cast<std::uint8_t>(note.velocity)
                };
                events.push_back(std::move(noteOn));
            }
        }

        tracks.push_back(buildMidiTrack(std::move(events)));
        ++trackIndex;
    }

    std::vector<std::uint8_t> midi;
    appendMidiText(midi, "MThd");
    appendMidiU32(midi, 6);
    appendMidiU16(midi, 1);
    appendMidiU16(midi, static_cast<std::uint16_t>(tracks.size()));
    appendMidiU16(midi, static_cast<std::uint16_t>(ticksPerQuarter));
    for (const auto& track : tracks) {
        midi.insert(midi.end(), track.begin(), track.end());
    }
    return midi;
}

std::string serializeProjectState(const ProjectState& project) {
    std::ostringstream stream;
    stream << "musicgraph-project-state/v5\n";
    writeString(stream, project.metadata.schemaVersion);
    writeString(stream, project.metadata.projectId);
    writeString(stream, project.metadata.title);
    writeString(stream, project.completeSongId);

    writeSize(stream, project.tempoMap.size());
    for (const auto& tempo : project.tempoMap) {
        writeDouble(stream, tempo.beat);
        writeDouble(stream, tempo.bpm);
    }

    writeSize(stream, project.timeSignatureMap.size());
    for (const auto& signature : project.timeSignatureMap) {
        writeDouble(stream, signature.beat);
        writeInt(stream, signature.numerator);
        writeInt(stream, signature.denominator);
    }

    writeSize(stream, project.keyMap.size());
    for (const auto& key : project.keyMap) {
        writeDouble(stream, key.beat);
        writeString(stream, key.root);
        writeString(stream, key.mode);
    }

    writeSize(stream, project.rawPerformanceEvents.size());
    for (const auto& event : project.rawPerformanceEvents) {
        writeString(stream, event.id);
        writeString(stream, event.type);
        writeDouble(stream, event.beat);
        writeInt(stream, event.pitch);
        writeInt(stream, event.velocity);
    }

    writeSize(stream, project.catalogSources.size());
    for (const auto& source : project.catalogSources) {
        writeString(stream, source.id);
        writeString(stream, source.path);
        writeString(stream, source.schemaVersion);
    }

    writeSize(stream, project.sections.size());
    for (const auto& section : project.sections) {
        writeString(stream, section.id);
        writeString(stream, section.name);
        writeString(stream, section.purpose);
        writeDouble(stream, section.loop.startBeat);
        writeDouble(stream, section.loop.endBeat);
        writeString(stream, section.loopPolicy);
    }

    writeSize(stream, project.subsectionSkeletons.size());
    for (const auto& skeleton : project.subsectionSkeletons) {
        writeString(stream, skeleton.id);
        writeString(stream, skeleton.sectionId);
        writeString(stream, skeleton.function);
    }

    writeSize(stream, project.tracks.size());
    for (const auto& track : project.tracks) {
        writeString(stream, track.id);
        writeString(stream, track.sectionId);
        writeString(stream, track.role);
        writeString(stream, track.instrumentSlotId);
        writeInt(stream, track.muted ? 1 : 0);
        writeInt(stream, track.soloed ? 1 : 0);
        writeInt(stream, track.recordArmed ? 1 : 0);
    }

    writeSize(stream, project.sectionAssetManifests.size());
    for (const auto& manifest : project.sectionAssetManifests) {
        writeString(stream, manifest.sectionId);
        writeSize(stream, manifest.roleAssets.size());
        for (const auto& asset : manifest.roleAssets) {
            writeString(stream, asset.trackId);
            writeString(stream, asset.role);
            writeString(stream, asset.label);
            writeInt(stream, asset.required ? 1 : 0);
        }
    }

    writeSize(stream, project.clips.size());
    for (const auto& clip : project.clips) {
        writeString(stream, clip.id);
        writeString(stream, clip.sectionId);
        writeString(stream, clip.trackId);
        writeSize(stream, clip.notes.size());
        for (const auto& note : clip.notes) {
            writeNote(stream, note);
        }
        writeSize(stream, clip.takeLanes.size());
        for (const auto& takeLane : clip.takeLanes) {
            writeString(stream, takeLane.id);
            writeString(stream, takeLane.name);
            writeInt(stream, takeLane.active ? 1 : 0);
            writeSize(stream, takeLane.notes.size());
            for (const auto& note : takeLane.notes) {
                writeNote(stream, note);
            }
        }
    }

    writeSize(stream, project.canonicalPatterns.size());
    for (const auto& pattern : project.canonicalPatterns) {
        writeString(stream, pattern.id);
        writeString(stream, pattern.name);
        writeString(stream, pattern.instrumentRole);
        writeString(stream, pattern.sourceCatalogId);
    }

    writeSize(stream, project.patternInstances.size());
    for (const auto& instance : project.patternInstances) {
        writeString(stream, instance.id);
        writeString(stream, instance.canonicalPatternId);
        writeString(stream, toString(instance.materialRole));
        writeSizeVector(stream, instance.orderPath);
    }

    writeSize(stream, project.patternCollections.size());
    for (const auto& collection : project.patternCollections) {
        writeString(stream, collection.id);
        writeString(stream, collection.name);
    }

    writeSize(stream, project.sectionFamilies.size());
    for (const auto& family : project.sectionFamilies) {
        writeString(stream, family.id);
        writeString(stream, family.name);
        writeString(stream, family.purpose);
        writeString(stream, family.mode);
    }

    writeSize(stream, project.variationFamilies.size());
    for (const auto& family : project.variationFamilies) {
        writeString(stream, family.id);
        writeString(stream, family.name);
        writeString(stream, family.variationType);
    }

    writeSize(stream, project.callResponseGroups.size());
    for (const auto& group : project.callResponseGroups) {
        writeString(stream, group.id);
        writeString(stream, group.name);
    }

    writeSize(stream, project.relationships.size());
    for (const auto& edge : project.relationships) {
        writeRelationship(stream, edge);
    }

    writeSize(stream, project.proposals.size());
    for (const auto& proposal : project.proposals) {
        writeString(stream, proposal.id);
        writeString(stream, toString(proposal.status));
        writeString(stream, proposal.sectionId);
        writeString(stream, proposal.instrumentRole);
        writeString(stream, proposal.trackId);
        writeString(stream, proposal.prompt);
        writeString(stream, proposal.rationale);
        writeSize(stream, proposal.catalogEvidence.size());
        for (const auto& evidence : proposal.catalogEvidence) {
            writeString(stream, evidence.songId);
            writeString(stream, evidence.label);
            writeString(stream, evidence.sectionPatternId);
            writeString(stream, evidence.sectionPurpose);
            writeString(stream, evidence.role);
            writeString(stream, evidence.reason);
        }
        writeSize(stream, proposal.notes.size());
        for (const auto& note : proposal.notes) {
            writeNote(stream, note);
        }
    }

    writeSize(stream, project.commandLog.size());
    for (const auto& command : project.commandLog) {
        writeString(stream, command.id);
        writeString(stream, command.type);
        writeString(stream, command.summary);
    }

    return stream.str();
}

ProjectState parseProjectState(const std::string& serialized) {
    std::istringstream stream(serialized);
    std::string magic;
    std::getline(stream, magic);
    if (magic != "musicgraph-project-state/v1"
            && magic != "musicgraph-project-state/v2"
            && magic != "musicgraph-project-state/v3"
            && magic != "musicgraph-project-state/v4"
            && magic != "musicgraph-project-state/v5") {
        throw std::invalid_argument("unsupported project state format");
    }
    const bool hasProposalReviewMetadata = magic == "musicgraph-project-state/v2"
        || magic == "musicgraph-project-state/v3"
        || magic == "musicgraph-project-state/v4"
        || magic == "musicgraph-project-state/v5";
    const bool hasTrackControlState = magic == "musicgraph-project-state/v3"
        || magic == "musicgraph-project-state/v4"
        || magic == "musicgraph-project-state/v5";
    const bool hasSectionLoopPolicy = magic == "musicgraph-project-state/v4"
        || magic == "musicgraph-project-state/v5";
    const bool hasSectionAssetManifests = magic == "musicgraph-project-state/v5";

    ProjectState project;
    project.metadata.schemaVersion = readString(stream, "metadata schemaVersion");
    project.metadata.projectId = readString(stream, "metadata projectId");
    project.metadata.title = readString(stream, "metadata title");
    project.completeSongId = readString(stream, "completeSongId");

    std::size_t tempoCount = readSize(stream, "tempo map count");
    project.tempoMap.reserve(tempoCount);
    for (std::size_t i = 0; i < tempoCount; ++i) {
        project.tempoMap.push_back({
            readDouble(stream, "tempo beat"),
            readDouble(stream, "tempo bpm"),
        });
    }

    std::size_t signatureCount = readSize(stream, "time signature map count");
    project.timeSignatureMap.reserve(signatureCount);
    for (std::size_t i = 0; i < signatureCount; ++i) {
        project.timeSignatureMap.push_back({
            readDouble(stream, "time signature beat"),
            readInt(stream, "time signature numerator"),
            readInt(stream, "time signature denominator"),
        });
    }

    std::size_t keyCount = readSize(stream, "key map count");
    project.keyMap.reserve(keyCount);
    for (std::size_t i = 0; i < keyCount; ++i) {
        project.keyMap.push_back({
            readDouble(stream, "key beat"),
            readString(stream, "key root"),
            readString(stream, "key mode"),
        });
    }

    std::size_t rawEventCount = readSize(stream, "raw performance event count");
    project.rawPerformanceEvents.reserve(rawEventCount);
    for (std::size_t i = 0; i < rawEventCount; ++i) {
        RawPerformanceEvent event;
        event.id = readString(stream, "raw event id");
        event.type = readString(stream, "raw event type");
        event.beat = readDouble(stream, "raw event beat");
        event.pitch = readInt(stream, "raw event pitch");
        event.velocity = readInt(stream, "raw event velocity");
        project.rawPerformanceEvents.push_back(std::move(event));
    }

    std::size_t catalogSourceCount = readSize(stream, "catalog source count");
    project.catalogSources.reserve(catalogSourceCount);
    for (std::size_t i = 0; i < catalogSourceCount; ++i) {
        CatalogSource source;
        source.id = readString(stream, "catalog source id");
        source.path = readString(stream, "catalog source path");
        source.schemaVersion = readString(stream, "catalog source schemaVersion");
        project.catalogSources.push_back(std::move(source));
    }

    std::size_t sectionCount = readSize(stream, "section count");
    project.sections.reserve(sectionCount);
    for (std::size_t i = 0; i < sectionCount; ++i) {
        Section section;
        section.id = readString(stream, "section id");
        section.name = readString(stream, "section name");
        section.purpose = readString(stream, "section purpose");
        section.loop.startBeat = readDouble(stream, "section loop startBeat");
        section.loop.endBeat = readDouble(stream, "section loop endBeat");
        section.loopPolicy = hasSectionLoopPolicy ? readString(stream, "section loop policy") : "loop";
        project.sections.push_back(std::move(section));
    }

    std::size_t skeletonCount = readSize(stream, "subsection skeleton count");
    project.subsectionSkeletons.reserve(skeletonCount);
    for (std::size_t i = 0; i < skeletonCount; ++i) {
        SubsectionSkeleton skeleton;
        skeleton.id = readString(stream, "subsection skeleton id");
        skeleton.sectionId = readString(stream, "subsection skeleton sectionId");
        skeleton.function = readString(stream, "subsection skeleton function");
        project.subsectionSkeletons.push_back(std::move(skeleton));
    }

    std::size_t trackCount = readSize(stream, "track count");
    project.tracks.reserve(trackCount);
    for (std::size_t i = 0; i < trackCount; ++i) {
        InstrumentRoleTrack track;
        track.id = readString(stream, "track id");
        track.sectionId = readString(stream, "track sectionId");
        track.role = readString(stream, "track role");
        track.instrumentSlotId = readString(stream, "track instrumentSlotId");
        if (hasTrackControlState) {
            track.muted = readInt(stream, "track muted") != 0;
            track.soloed = readInt(stream, "track soloed") != 0;
            track.recordArmed = readInt(stream, "track recordArmed") != 0;
        }
        project.tracks.push_back(std::move(track));
    }

    if (hasSectionAssetManifests) {
        std::size_t manifestCount = readSize(stream, "section asset manifest count");
        project.sectionAssetManifests.reserve(manifestCount);
        for (std::size_t i = 0; i < manifestCount; ++i) {
            SectionAssetManifest manifest;
            manifest.sectionId = readString(stream, "section asset manifest sectionId");
            std::size_t assetCount = readSize(stream, "section asset count");
            manifest.roleAssets.reserve(assetCount);
            for (std::size_t j = 0; j < assetCount; ++j) {
                SectionAssetRequirement asset;
                asset.trackId = readString(stream, "section asset trackId");
                asset.role = readString(stream, "section asset role");
                asset.label = readString(stream, "section asset label");
                asset.required = readInt(stream, "section asset required") != 0;
                manifest.roleAssets.push_back(std::move(asset));
            }
            project.sectionAssetManifests.push_back(std::move(manifest));
        }
    }

    std::size_t clipCount = readSize(stream, "clip count");
    project.clips.reserve(clipCount);
    for (std::size_t i = 0; i < clipCount; ++i) {
        Clip clip;
        clip.id = readString(stream, "clip id");
        clip.sectionId = readString(stream, "clip sectionId");
        clip.trackId = readString(stream, "clip trackId");
        std::size_t noteCount = readSize(stream, "clip note count");
        clip.notes.reserve(noteCount);
        for (std::size_t j = 0; j < noteCount; ++j) {
            clip.notes.push_back(readNote(stream));
        }
        std::size_t takeLaneCount = readSize(stream, "clip take lane count");
        clip.takeLanes.reserve(takeLaneCount);
        for (std::size_t j = 0; j < takeLaneCount; ++j) {
            TakeLane takeLane;
            takeLane.id = readString(stream, "take lane id");
            takeLane.name = readString(stream, "take lane name");
            takeLane.active = readInt(stream, "take lane active") != 0;
            std::size_t takeNoteCount = readSize(stream, "take lane note count");
            takeLane.notes.reserve(takeNoteCount);
            for (std::size_t k = 0; k < takeNoteCount; ++k) {
                takeLane.notes.push_back(readNote(stream));
            }
            clip.takeLanes.push_back(std::move(takeLane));
        }
        project.clips.push_back(std::move(clip));
    }

    std::size_t canonicalPatternCount = readSize(stream, "canonical pattern count");
    project.canonicalPatterns.reserve(canonicalPatternCount);
    for (std::size_t i = 0; i < canonicalPatternCount; ++i) {
        CanonicalPattern pattern;
        pattern.id = readString(stream, "canonical pattern id");
        pattern.name = readString(stream, "canonical pattern name");
        pattern.instrumentRole = readString(stream, "canonical pattern instrumentRole");
        pattern.sourceCatalogId = readString(stream, "canonical pattern sourceCatalogId");
        project.canonicalPatterns.push_back(std::move(pattern));
    }

    std::size_t patternInstanceCount = readSize(stream, "pattern instance count");
    project.patternInstances.reserve(patternInstanceCount);
    for (std::size_t i = 0; i < patternInstanceCount; ++i) {
        PatternInstance instance;
        instance.id = readString(stream, "pattern instance id");
        instance.canonicalPatternId = readString(stream, "pattern instance canonicalPatternId");
        instance.materialRole = parseMaterialRole(readString(stream, "pattern instance materialRole"));
        instance.orderPath = readSizeVector(stream, "pattern instance orderPath");
        project.patternInstances.push_back(std::move(instance));
    }

    std::size_t patternCollectionCount = readSize(stream, "pattern collection count");
    project.patternCollections.reserve(patternCollectionCount);
    for (std::size_t i = 0; i < patternCollectionCount; ++i) {
        PatternCollection collection;
        collection.id = readString(stream, "pattern collection id");
        collection.name = readString(stream, "pattern collection name");
        project.patternCollections.push_back(std::move(collection));
    }

    std::size_t sectionFamilyCount = readSize(stream, "section family count");
    project.sectionFamilies.reserve(sectionFamilyCount);
    for (std::size_t i = 0; i < sectionFamilyCount; ++i) {
        SectionFamily family;
        family.id = readString(stream, "section family id");
        family.name = readString(stream, "section family name");
        family.purpose = readString(stream, "section family purpose");
        family.mode = readString(stream, "section family mode");
        project.sectionFamilies.push_back(std::move(family));
    }

    std::size_t variationFamilyCount = readSize(stream, "variation family count");
    project.variationFamilies.reserve(variationFamilyCount);
    for (std::size_t i = 0; i < variationFamilyCount; ++i) {
        VariationFamily family;
        family.id = readString(stream, "variation family id");
        family.name = readString(stream, "variation family name");
        family.variationType = readString(stream, "variation family variationType");
        project.variationFamilies.push_back(std::move(family));
    }

    std::size_t callResponseGroupCount = readSize(stream, "call response group count");
    project.callResponseGroups.reserve(callResponseGroupCount);
    for (std::size_t i = 0; i < callResponseGroupCount; ++i) {
        CallResponseGroup group;
        group.id = readString(stream, "call response group id");
        group.name = readString(stream, "call response group name");
        project.callResponseGroups.push_back(std::move(group));
    }

    std::size_t edgeCount = readSize(stream, "relationship count");
    project.relationships.reserve(edgeCount);
    for (std::size_t i = 0; i < edgeCount; ++i) {
        project.relationships.push_back(readRelationship(stream));
    }

    std::size_t proposalCount = readSize(stream, "proposal count");
    project.proposals.reserve(proposalCount);
    for (std::size_t i = 0; i < proposalCount; ++i) {
        Proposal proposal;
        proposal.id = readString(stream, "proposal id");
        proposal.status = parseProposalStatus(readString(stream, "proposal status"));
        proposal.sectionId = readString(stream, "proposal sectionId");
        proposal.instrumentRole = readString(stream, "proposal instrumentRole");
        proposal.trackId = readString(stream, "proposal trackId");
        if (hasProposalReviewMetadata) {
            proposal.prompt = readString(stream, "proposal prompt");
            proposal.rationale = readString(stream, "proposal rationale");
            std::size_t evidenceCount = readSize(stream, "proposal catalog evidence count");
            proposal.catalogEvidence.reserve(evidenceCount);
            for (std::size_t j = 0; j < evidenceCount; ++j) {
                ProposalCatalogEvidence evidence;
                evidence.songId = readString(stream, "proposal evidence songId");
                evidence.label = readString(stream, "proposal evidence label");
                evidence.sectionPatternId = readString(stream, "proposal evidence sectionPatternId");
                evidence.sectionPurpose = readString(stream, "proposal evidence sectionPurpose");
                evidence.role = readString(stream, "proposal evidence role");
                evidence.reason = readString(stream, "proposal evidence reason");
                proposal.catalogEvidence.push_back(std::move(evidence));
            }
        }
        std::size_t noteCount = readSize(stream, "proposal note count");
        proposal.notes.reserve(noteCount);
        for (std::size_t j = 0; j < noteCount; ++j) {
            proposal.notes.push_back(readNote(stream));
        }
        project.proposals.push_back(std::move(proposal));
    }

    std::size_t commandCount = readSize(stream, "command count");
    project.commandLog.reserve(commandCount);
    for (std::size_t i = 0; i < commandCount; ++i) {
        CommandLogEntry command;
        command.id = readString(stream, "command id");
        command.type = readString(stream, "command type");
        command.summary = readString(stream, "command summary");
        project.commandLog.push_back(std::move(command));
    }

    return project;
}

void captureUndoState(ProjectHistory& history, const ProjectState& project) {
    history.undoStates.push_back(serializeProjectState(project));
    history.redoStates.clear();
}

bool undoProjectState(ProjectState& project, ProjectHistory& history) {
    if (history.undoStates.empty()) {
        return false;
    }
    history.redoStates.push_back(serializeProjectState(project));
    project = parseProjectState(history.undoStates.back());
    history.undoStates.pop_back();
    return true;
}

bool redoProjectState(ProjectState& project, ProjectHistory& history) {
    if (history.redoStates.empty()) {
        return false;
    }
    history.undoStates.push_back(serializeProjectState(project));
    project = parseProjectState(history.redoStates.back());
    history.redoStates.pop_back();
    return true;
}

std::string toString(EndpointKind kind) {
    switch (kind) {
    case EndpointKind::Song: return "song";
    case EndpointKind::CompleteSong: return "complete_song";
    case EndpointKind::Section: return "section";
    case EndpointKind::SubsectionSkeleton: return "subsection_skeleton";
    case EndpointKind::InstrumentRole: return "instrument_role";
    case EndpointKind::Clip: return "clip";
    case EndpointKind::CanonicalPattern: return "canonical_pattern";
    case EndpointKind::PatternInstance: return "pattern_instance";
    case EndpointKind::SectionFamily: return "section_family";
    case EndpointKind::VariationFamily: return "variation_family";
    case EndpointKind::CallResponseGroup: return "call_response_group";
    case EndpointKind::PatternCollection: return "pattern_collection";
    case EndpointKind::Note: return "note";
    case EndpointKind::Proposal: return "proposal";
    case EndpointKind::CatalogSource: return "catalog_source";
    }
    return "unknown";
}

std::string toString(EdgeType type) {
    switch (type) {
    case EdgeType::Contains: return "contains";
    case EdgeType::Instantiates: return "instantiates";
    case EdgeType::RepetitionOf: return "repetition_of";
    case EdgeType::VariationOf: return "variation_of";
    case EdgeType::SimplificationOf: return "simplification_of";
    case EdgeType::RhythmicVariationOf: return "rhythmic_variation_of";
    case EdgeType::BelongsToFamily: return "belongs_to_family";
    case EdgeType::DerivedFromProposal: return "derived_from_proposal";
    case EdgeType::ImportedFrom: return "imported_from";
    }
    return "unknown";
}

std::string toString(MaterialRole role) {
    switch (role) {
    case MaterialRole::SongRoot: return "song_root";
    case MaterialRole::NewMaterial: return "new_material";
    case MaterialRole::CanonicalReuse: return "canonical_reuse";
    case MaterialRole::Repetition: return "repetition";
    case MaterialRole::Variation: return "variation";
    case MaterialRole::RhythmicVariation: return "rhythmic_variation";
    case MaterialRole::Simplification: return "simplification";
    case MaterialRole::LinkedDerivation: return "linked_derivation";
    }
    return "unknown";
}

std::string toString(ProposalStatus status) {
    switch (status) {
    case ProposalStatus::Pending: return "pending";
    case ProposalStatus::Auditioned: return "auditioned";
    case ProposalStatus::Accepted: return "accepted";
    case ProposalStatus::Rejected: return "rejected";
    case ProposalStatus::PartiallyAccepted: return "partially_accepted";
    }
    return "unknown";
}

} // namespace musicgraph
