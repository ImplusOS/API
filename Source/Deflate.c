#include "Deflate.h"

#include <string.h>

#define MATCH_MIN        3u
#define MATCH_MAX        258u
#define CHAIN_MAX        48u
#define CODE_BITS_MAX    15u
#define LENGTH_BITS_MAX  7u
#define LENGTH_CODES     19u
#define END_OF_BLOCK     256u
#define FIXED_LITERALS   288u
#define NO_POSITION      (-1)
#define TOKEN_MATCH      0x80000000u

static const uint16_t k_length_base[29] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258,
};
static const uint8_t k_length_extra[29] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
    3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
};
static const uint16_t k_distance_base[30] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
    1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577,
};
static const uint8_t k_distance_extra[30] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8,
    9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
};
static const uint8_t k_length_order[LENGTH_CODES] = {
    16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15,
};

uint32_t crc32_update(uint32_t crc, const void *data, size_t size)
{
    static const uint32_t table[16] = {
        0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu,
        0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
        0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
        0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu,
    };
    const uint8_t *p = data;
    crc = ~crc;
    while (size-- > 0u) {
        crc ^= *p++;
        crc = (crc >> 4) ^ table[crc & 15u];
        crc = (crc >> 4) ^ table[crc & 15u];
    }
    return ~crc;
}

static uint32_t length_code(uint32_t length)
{
    uint32_t code = 28u;
    while (k_length_base[code] > length) --code;
    return code;
}

static uint32_t distance_code(uint32_t distance)
{
    uint32_t code = 29u;
    while (k_distance_base[code] > distance) --code;
    return code;
}

static void flush_out(deflate_encoder_t *e)
{
    if (e->out_size != 0u && !e->failed && !e->write(e->context, e->out, e->out_size)) {
        e->failed = true;
    }
    e->out_size = 0u;
}

static void put_bits(deflate_encoder_t *e, uint32_t value, uint32_t count)
{
    e->bits |= value << e->bit_count;
    e->bit_count += count;
    while (e->bit_count >= 8u) {
        if (e->out_size == sizeof(e->out)) flush_out(e);
        e->out[e->out_size++] = (uint8_t)e->bits;
        e->bits >>= 8;
        e->bit_count -= 8u;
    }
}

static void make_lengths(const uint32_t *uses, uint32_t count, uint32_t longest, uint8_t *lengths)
{
    uint16_t order[DEFLATE_LITERALS];
    uint32_t used = 0u;
    memset(lengths, 0, count);
    for (uint32_t i = 0u; i < count; ++i) {
        if (uses[i] == 0u) continue;
        uint32_t at = used++;
        while (at > 0u && uses[order[at - 1u]] > uses[i]) {
            order[at] = order[at - 1u];
            --at;
        }
        order[at] = (uint16_t)i;
    }
    if (used == 0u) return;
    if (used == 1u) {
        lengths[order[0]] = 1u;
        return;
    }

    uint32_t weight[DEFLATE_LITERALS * 2u];
    uint16_t parent[DEFLATE_LITERALS * 2u];
    uint32_t leaf = 0u;
    uint32_t node = used;
    uint32_t next = used;
    for (uint32_t i = 0u; i < used; ++i) weight[i] = uses[order[i]];
    while (next < used * 2u - 1u) {
        uint32_t sum = 0u;
        for (uint32_t k = 0u; k < 2u; ++k) {
            const bool take_leaf = leaf < used && (node >= next || weight[leaf] <= weight[node]);
            const uint32_t pick = take_leaf ? leaf++ : node++;
            sum += weight[pick];
            parent[pick] = (uint16_t)next;
        }
        weight[next++] = sum;
    }

    uint32_t per_length[CODE_BITS_MAX + 1u] = {0};
    uint8_t depth[DEFLATE_LITERALS * 2u];
    depth[next - 1u] = 0u;
    for (uint32_t i = next - 1u; i-- > 0u;) {
        const uint32_t deep = (uint32_t)depth[parent[i]] + 1u;
        depth[i] = (uint8_t)(deep > 254u ? 254u : deep);
        if (i < used) ++per_length[deep > longest ? longest : deep];
    }

    uint32_t total = 0u;
    for (uint32_t bits = 1u; bits <= longest; ++bits) {
        total += per_length[bits] << (longest - bits);
    }
    while (total > (1u << longest)) {
        uint32_t bits = longest - 1u;
        while (per_length[bits] == 0u) --bits;
        --per_length[bits];
        per_length[bits + 1u] += 2u;
        --per_length[longest];
        --total;
    }

    uint32_t at = 0u;
    for (uint32_t bits = longest; bits >= 1u; --bits) {
        for (uint32_t i = 0u; i < per_length[bits]; ++i) lengths[order[at++]] = (uint8_t)bits;
    }
}

static void make_codes(const uint8_t *lengths, uint32_t count, uint16_t *codes)
{
    uint32_t per_length[CODE_BITS_MAX + 1u] = {0};
    uint32_t next[CODE_BITS_MAX + 2u] = {0};
    for (uint32_t i = 0u; i < count; ++i) ++per_length[lengths[i]];
    per_length[0] = 0u;
    for (uint32_t bits = 1u; bits <= CODE_BITS_MAX; ++bits) {
        next[bits + 1u] = (next[bits] + per_length[bits]) << 1;
    }
    for (uint32_t i = 0u; i < count; ++i) {
        if (lengths[i] == 0u) continue;
        uint32_t code = next[lengths[i]]++;
        uint32_t reversed = 0u;
        for (uint32_t bit = 0u; bit < lengths[i]; ++bit, code >>= 1) {
            reversed = (reversed << 1) | (code & 1u);
        }
        codes[i] = (uint16_t)reversed;
    }
}

static void write_block(deflate_encoder_t *e, bool last)
{
    uint8_t lengths[DEFLATE_LITERALS + DEFLATE_DISTANCES];
    uint8_t distance_lengths[DEFLATE_DISTANCES];
    uint16_t literal_codes[DEFLATE_LITERALS] = {0};
    uint16_t distance_codes[DEFLATE_DISTANCES] = {0};
    ++e->literal_uses[END_OF_BLOCK];
    make_lengths(e->literal_uses, DEFLATE_LITERALS, CODE_BITS_MAX, lengths);
    make_lengths(e->distance_uses, DEFLATE_DISTANCES, CODE_BITS_MAX, distance_lengths);
    make_codes(lengths, DEFLATE_LITERALS, literal_codes);
    make_codes(distance_lengths, DEFLATE_DISTANCES, distance_codes);

    uint32_t literals = DEFLATE_LITERALS;
    while (literals > 257u && lengths[literals - 1u] == 0u) --literals;
    uint32_t distances = DEFLATE_DISTANCES;
    while (distances > 1u && distance_lengths[distances - 1u] == 0u) --distances;
    memmove(&lengths[literals], distance_lengths, distances);

    uint8_t symbols[DEFLATE_LITERALS + DEFLATE_DISTANCES];
    uint8_t extras[DEFLATE_LITERALS + DEFLATE_DISTANCES];
    uint32_t symbol_count = 0u;
    uint32_t uses[LENGTH_CODES] = {0};
    const uint32_t all = literals + distances;
    for (uint32_t i = 0u; i < all;) {
        const uint8_t value = lengths[i];
        uint32_t run = 1u;
        while (i + run < all && lengths[i + run] == value) ++run;
        i += run;
        if (value != 0u) {
            symbols[symbol_count] = value;
            extras[symbol_count++] = 0u;
            ++uses[value];
            --run;
        }
        const uint32_t least = 3u;
        const uint32_t most = value == 0u ? 138u : 6u;
        while (run >= least) {
            const uint32_t take = run > most ? most : run;
            const uint8_t symbol = value != 0u ? 16u : take > 10u ? 18u : 17u;
            symbols[symbol_count] = symbol;
            extras[symbol_count++] = (uint8_t)(take - (symbol == 18u ? 11u : 3u));
            ++uses[symbol];
            run -= take;
        }
        while (run-- > 0u) {
            symbols[symbol_count] = value;
            extras[symbol_count++] = 0u;
            ++uses[value];
        }
    }
    uint8_t code_lengths[LENGTH_CODES];
    uint16_t code_codes[LENGTH_CODES] = {0};
    make_lengths(uses, LENGTH_CODES, LENGTH_BITS_MAX, code_lengths);
    make_codes(code_lengths, LENGTH_CODES, code_codes);
    uint32_t ordered = LENGTH_CODES;
    while (ordered > 4u && code_lengths[k_length_order[ordered - 1u]] == 0u) --ordered;

    put_bits(e, last ? 1u : 0u, 1u);
    put_bits(e, 2u, 2u);
    put_bits(e, literals - 257u, 5u);
    put_bits(e, distances - 1u, 5u);
    put_bits(e, ordered - 4u, 4u);
    for (uint32_t i = 0u; i < ordered; ++i) put_bits(e, code_lengths[k_length_order[i]], 3u);
    for (uint32_t i = 0u; i < symbol_count; ++i) {
        const uint8_t symbol = symbols[i];
        put_bits(e, code_codes[symbol], code_lengths[symbol]);
        if (symbol >= 16u) put_bits(e, extras[i], symbol == 16u ? 2u : symbol == 17u ? 3u : 7u);
    }

    for (uint32_t i = 0u; i < e->token_count; ++i) {
        const uint32_t token = e->tokens[i];
        if ((token & TOKEN_MATCH) == 0u) {
            put_bits(e, literal_codes[token], lengths[token]);
            continue;
        }
        const uint32_t length = ((token >> 16) & 0xFFu) + MATCH_MIN;
        const uint32_t distance = (token & 0xFFFFu) + 1u;
        const uint32_t lc = length_code(length);
        const uint32_t dc = distance_code(distance);
        put_bits(e, literal_codes[257u + lc], lengths[257u + lc]);
        put_bits(e, length - k_length_base[lc], k_length_extra[lc]);
        put_bits(e, distance_codes[dc], distance_lengths[dc]);
        put_bits(e, distance - k_distance_base[dc], k_distance_extra[dc]);
    }
    put_bits(e, literal_codes[END_OF_BLOCK], lengths[END_OF_BLOCK]);
}

static uint32_t hash_at(const uint8_t *p)
{
    const uint32_t v = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
    return (v * 0x9E3779B1u) >> 17;
}

static void remember(deflate_encoder_t *e, uint32_t at, uint32_t end)
{
    if (at + MATCH_MIN > end) return;
    const uint32_t h = hash_at(&e->history[at]);
    e->previous[at] = e->head[h];
    e->head[h] = (int32_t)at;
}

static uint32_t find_match(const deflate_encoder_t *e, uint32_t at, uint32_t end, uint32_t *from)
{
    if (at + MATCH_MIN > end) return 0u;
    const uint32_t most = end - at < MATCH_MAX ? end - at : MATCH_MAX;
    const uint8_t *here = &e->history[at];
    uint32_t best = 0u;
    int32_t candidate = e->head[hash_at(here)];
    for (uint32_t tries = 0u; candidate != NO_POSITION && tries < CHAIN_MAX; ++tries) {
        if (at - (uint32_t)candidate > DEFLATE_WINDOW) break;
        const uint8_t *there = &e->history[candidate];
        if (best == 0u || there[best] == here[best]) {
            uint32_t n = 0u;
            while (n < most && there[n] == here[n]) ++n;
            if (n > best) {
                best = n;
                *from = (uint32_t)candidate;
                if (n == most) break;
            }
        }
        candidate = e->previous[candidate];
    }
    return best >= MATCH_MIN ? best : 0u;
}

static void encode_block(deflate_encoder_t *e, bool last)
{
    const uint32_t start = e->history_size;
    const uint32_t end = start + e->block_size;
    e->token_count = 0u;
    memset(e->literal_uses, 0, sizeof(e->literal_uses));
    memset(e->distance_uses, 0, sizeof(e->distance_uses));
    for (uint32_t at = start; at < end;) {
        uint32_t from = 0u;
        const uint32_t length = find_match(e, at, end, &from);
        if (length == 0u) {
            e->tokens[e->token_count++] = e->history[at];
            ++e->literal_uses[e->history[at]];
            remember(e, at++, end);
            continue;
        }
        const uint32_t distance = at - from;
        e->tokens[e->token_count++] = TOKEN_MATCH | ((length - MATCH_MIN) << 16) | (distance - 1u);
        ++e->literal_uses[257u + length_code(length)];
        ++e->distance_uses[distance_code(distance)];
        for (uint32_t i = 0u; i < length; ++i) remember(e, at++, end);
    }
    write_block(e, last);

    const uint32_t keep = end < DEFLATE_WINDOW ? end : DEFLATE_WINDOW;
    const int32_t shift = (int32_t)(end - keep);
    if (shift != 0) {
        memmove(e->history, &e->history[shift], keep);
        for (uint32_t i = 0u; i < DEFLATE_HASH_SIZE; ++i) {
            e->head[i] = e->head[i] >= shift ? e->head[i] - shift : NO_POSITION;
        }
        for (uint32_t i = 0u; i < keep; ++i) {
            const int32_t p = e->previous[(uint32_t)shift + i];
            e->previous[i] = p >= shift ? p - shift : NO_POSITION;
        }
    }
    e->history_size = keep;
    e->block_size = 0u;
}

void deflate_begin(deflate_encoder_t *e, deflate_write_t write, void *context)
{
    memset(e, 0, sizeof(*e));
    e->write = write;
    e->context = context;
    for (uint32_t i = 0u; i < DEFLATE_HASH_SIZE; ++i) e->head[i] = NO_POSITION;
    for (uint32_t i = 0u; i < DEFLATE_WINDOW + DEFLATE_BLOCK; ++i) e->previous[i] = NO_POSITION;
}

bool deflate_add(deflate_encoder_t *e, const void *data, size_t size)
{
    const uint8_t *p = data;
    while (size != 0u && !e->failed) {
        if (e->block_size == DEFLATE_BLOCK) encode_block(e, false);
        const size_t room = DEFLATE_BLOCK - e->block_size;
        const size_t take = size < room ? size : room;
        memcpy(&e->history[e->history_size + e->block_size], p, take);
        e->block_size += (uint32_t)take;
        p += take;
        size -= take;
    }
    return !e->failed;
}

bool deflate_finish(deflate_encoder_t *e)
{
    encode_block(e, true);
    if (e->bit_count != 0u) put_bits(e, 0u, 8u - e->bit_count);
    flush_out(e);
    return !e->failed;
}

typedef struct {
    uint16_t count[CODE_BITS_MAX + 1u];
    uint16_t symbol[FIXED_LITERALS];
} code_table_t;

static uint32_t take_bits(deflate_decoder_t *d, uint32_t count)
{
    while (d->bit_count < count) {
        if (d->in_at == d->in_size) {
            const int64_t got = d->failed ? 0 : d->read(d->context, d->in, sizeof(d->in));
            if (got <= 0) {
                d->failed = true;
                return 0u;
            }
            d->in_at = 0u;
            d->in_size = (uint32_t)got;
        }
        d->bits |= (uint32_t)d->in[d->in_at++] << d->bit_count;
        d->bit_count += 8u;
    }
    const uint32_t value = d->bits & ((1u << count) - 1u);
    d->bits >>= count;
    d->bit_count -= count;
    return value;
}

static bool build_table(code_table_t *t, const uint8_t *lengths, uint32_t count)
{
    uint16_t offset[CODE_BITS_MAX + 2u] = {0};
    memset(t->count, 0, sizeof(t->count));
    for (uint32_t i = 0u; i < count; ++i) ++t->count[lengths[i]];
    int32_t left = 1;
    for (uint32_t bits = 1u; bits <= CODE_BITS_MAX; ++bits) {
        left = left * 2 - (int32_t)t->count[bits];
        if (left < 0) return false;
        offset[bits + 1u] = (uint16_t)(offset[bits] + t->count[bits]);
    }
    for (uint32_t i = 0u; i < count; ++i) {
        if (lengths[i] != 0u) t->symbol[offset[lengths[i]]++] = (uint16_t)i;
    }
    t->count[0] = 0u;
    return true;
}

static uint32_t take_symbol(deflate_decoder_t *d, const code_table_t *t)
{
    int32_t code = 0;
    int32_t first = 0;
    int32_t index = 0;
    for (uint32_t bits = 1u; bits <= CODE_BITS_MAX && !d->failed; ++bits) {
        code |= (int32_t)take_bits(d, 1u);
        const int32_t count = t->count[bits];
        if (code - count < first) return t->symbol[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    d->failed = true;
    return END_OF_BLOCK;
}

static void send_window(deflate_decoder_t *d)
{
    if (d->window_at > d->window_sent &&
        !d->write(d->context, &d->window[d->window_sent], d->window_at - d->window_sent)) {
        d->failed = true;
    }
    if (d->window_at == DEFLATE_WINDOW) d->window_at = 0u;
    d->window_sent = d->window_at;
}

static void put_byte(deflate_decoder_t *d, uint8_t value)
{
    if (d->produced == d->limit) {
        d->failed = true;
        return;
    }
    d->window[d->window_at++] = value;
    ++d->produced;
    if (d->window_at == DEFLATE_WINDOW) send_window(d);
}

static void decode_stored(deflate_decoder_t *d)
{
    d->bits >>= d->bit_count & 7u;
    d->bit_count &= ~7u;
    const uint32_t size = take_bits(d, 16u);
    const uint32_t check = take_bits(d, 16u);
    if ((size ^ check) != 0xFFFFu) d->failed = true;
    for (uint32_t i = 0u; i < size && !d->failed; ++i) put_byte(d, (uint8_t)take_bits(d, 8u));
}

static bool read_tables(deflate_decoder_t *d, code_table_t *literals, code_table_t *distances)
{
    uint8_t lengths[FIXED_LITERALS + 32u];
    const uint32_t literal_count = take_bits(d, 5u) + 257u;
    const uint32_t distance_count = take_bits(d, 5u) + 1u;
    const uint32_t ordered = take_bits(d, 4u) + 4u;
    if (d->failed || literal_count > DEFLATE_LITERALS || distance_count > DEFLATE_DISTANCES) {
        return false;
    }
    memset(lengths, 0, sizeof(lengths));
    for (uint32_t i = 0u; i < ordered; ++i) lengths[k_length_order[i]] = (uint8_t)take_bits(d, 3u);
    if (!build_table(literals, lengths, LENGTH_CODES)) return false;
    uint32_t at = 0u;
    while (at < literal_count + distance_count) {
        const uint32_t symbol = take_symbol(d, literals);
        if (d->failed) return false;
        if (symbol < 16u) {
            lengths[at++] = (uint8_t)symbol;
            continue;
        }
        if (symbol == 16u && at == 0u) return false;
        const uint8_t value = symbol == 16u ? lengths[at - 1u] : 0u;
        uint32_t run = symbol == 16u ? 3u + take_bits(d, 2u)
                     : symbol == 17u ? 3u + take_bits(d, 3u)
                                     : 11u + take_bits(d, 7u);
        if (at + run > literal_count + distance_count) return false;
        while (run-- > 0u) lengths[at++] = value;
    }
    return !d->failed && lengths[END_OF_BLOCK] != 0u &&
           build_table(literals, lengths, literal_count) &&
           build_table(distances, &lengths[literal_count], distance_count);
}

static void fixed_tables(code_table_t *literals, code_table_t *distances)
{
    uint8_t lengths[FIXED_LITERALS];
    for (uint32_t i = 0u; i < FIXED_LITERALS; ++i) {
        lengths[i] = i < 144u ? 8u : i < 256u ? 9u : i < 280u ? 7u : 8u;
    }
    (void)build_table(literals, lengths, FIXED_LITERALS);
    memset(lengths, 5, DEFLATE_DISTANCES);
    (void)build_table(distances, lengths, DEFLATE_DISTANCES);
}

static void decode_codes(deflate_decoder_t *d, const code_table_t *literals,
                         const code_table_t *distances)
{
    while (!d->failed) {
        const uint32_t symbol = take_symbol(d, literals);
        if (symbol < END_OF_BLOCK) {
            put_byte(d, (uint8_t)symbol);
            continue;
        }
        if (symbol == END_OF_BLOCK) return;
        if (symbol > 285u) break;
        uint32_t length = k_length_base[symbol - 257u] +
                          take_bits(d, k_length_extra[symbol - 257u]);
        const uint32_t code = take_symbol(d, distances);
        if (code >= DEFLATE_DISTANCES) break;
        const uint32_t distance = k_distance_base[code] + take_bits(d, k_distance_extra[code]);
        if (distance > d->produced) break;
        while (length-- > 0u && !d->failed) {
            put_byte(d, d->window[(d->window_at + DEFLATE_WINDOW - distance) % DEFLATE_WINDOW]);
        }
    }
    d->failed = true;
}

bool deflate_decode(deflate_decoder_t *d, deflate_read_t read, deflate_write_t write,
                    void *context, uint64_t limit)
{
    code_table_t literals;
    code_table_t distances;
    memset(d, 0, sizeof(*d));
    d->read = read;
    d->write = write;
    d->context = context;
    d->limit = limit;
    bool last = false;
    while (!last && !d->failed) {
        last = take_bits(d, 1u) != 0u;
        const uint32_t kind = take_bits(d, 2u);
        if (d->failed) break;
        if (kind == 0u) {
            decode_stored(d);
        } else if (kind == 1u) {
            fixed_tables(&literals, &distances);
            decode_codes(d, &literals, &distances);
        } else if (kind == 2u && read_tables(d, &literals, &distances)) {
            decode_codes(d, &literals, &distances);
        } else {
            d->failed = true;
        }
    }
    if (!d->failed) send_window(d);
    return !d->failed;
}
