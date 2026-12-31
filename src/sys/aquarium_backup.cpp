#include "sys/aquarium_backup.h"

#include <bit>
#include <charconv>
#include <concepts>

namespace tt {
namespace {

// Version 1 stores unsigned integers and IEEE 754 floats in little-endian order.
// Only occupied fish and weed slots are serialized. CRC-32 follows the last slot.
class Writer {
public:
    std::string data;

    template<std::unsigned_integral T>
    bool field(T value)
    {
        constexpr char hex[] = "0123456789abcdef";
        for (size_t i = 0; i < sizeof(T); ++i) {
            data += hex[(value >> 4) & 15];
            data += hex[value & 15];
            value >>= 8;
        }
        return true;
    }

    bool field(float value) { return field(std::bit_cast<uint32_t>(value)); }
};

class Reader {
public:
    std::string_view data;

    template<std::unsigned_integral T>
    bool field(T& value)
    {
        if (data.size() < sizeof(T) * 2) {
            return false;
        }
        value = 0;
        for (size_t i = 0; i < sizeof(T); ++i) {
            unsigned byte{};
            const auto end = data.data() + 2;
            const auto result = std::from_chars(data.data(), end, byte, 16);
            if (result.ec != std::errc{} || result.ptr != end) {
                return false;
            }
            value |= static_cast<T>(byte) << (i * 8);
            data.remove_prefix(2);
        }
        return true;
    }

    bool field(float& value)
    {
        uint32_t bits{};
        if (!field(bits)) {
            return false;
        }
        value = std::bit_cast<float>(bits);
        return true;
    }
};

template<class Archive, class Save>
bool transfer(Archive& archive, Save& saved)
{
    if (!archive.field(saved.points) || !archive.field(saved.running_seconds) ||
        !archive.field(saved.seconds_since_feed) || !archive.field(saved.local_day) ||
        !archive.field(saved.today_feed_count) || !archive.field(saved.unlocked_mask) ||
        !archive.field(saved.has_weed_traits) || !archive.field(saved.has_round_weed_traits) ||
        !archive.field(saved.fish_count) || saved.fish_count > saved.fish.size()) {
        return false;
    }
    for (size_t i = 0; i < saved.fish_count; ++i) {
        auto& fish = saved.fish[i];
        if (!archive.field(fish.species) || !archive.field(fish.personality) ||
            !archive.field(fish.birth_unix_seconds) || !archive.field(fish.age_seconds) ||
            !archive.field(fish.feed_count) || !archive.field(fish.genes.appetite) ||
            !archive.field(fish.genes.timidity) || !archive.field(fish.genes.curiosity) ||
            !archive.field(fish.genes.preferred_depth)) {
            return false;
        }
    }
    const auto weeds = [&](auto& count, auto& heights, auto& traits) {
        if (!archive.field(count) || count > heights.size()) {
            return false;
        }
        for (size_t i = 0; i < count; ++i) {
            if (!archive.field(heights[i]) || !archive.field(traits[i])) {
                return false;
            }
        }
        return true;
    };
    return weeds(saved.weed_count, saved.weed_heights, saved.weed_traits) &&
           weeds(saved.prism_weed_count, saved.prism_weed_heights, saved.prism_weed_traits);
}

// The checksum covers the hex text, allowing integrity checks without an intermediate byte buffer.
uint32_t checksum(std::string_view data)
{
    uint32_t crc = UINT32_MAX;
    for (const unsigned char ch : data) {
        crc ^= ch;
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
        }
    }
    return ~crc;
}

}

std::string encode_aquarium_backup(const EcosystemSave& saved)
{
    Writer writer;
    writer.data.reserve(2 * sizeof(saved));
    if (!transfer(writer, saved)) {
        return {};
    }
    writer.field(checksum(writer.data));
    return std::move(writer.data);
}

bool decode_aquarium_backup(std::string_view data, EcosystemSave& saved)
{
    if (data.size() < 8) {
        return false;
    }
    Reader payload{data.substr(0, data.size() - 8)};
    Reader trailer{data.substr(data.size() - 8)};
    uint32_t crc{};
    return trailer.field(crc) && crc == checksum(payload.data) &&
           transfer(payload, saved) && payload.data.empty();
}

}
