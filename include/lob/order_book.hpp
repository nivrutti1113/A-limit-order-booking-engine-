#pragma once

#include "types.hpp"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lob {

// Pre-declaration
struct LimitLevel;

// ============================================================================
// Order Node (Intrusive doubly-linked list node)
// ============================================================================
struct alignas(64) Order {
    OrderId id{0};
    Price price{0};
    Qty qty{0};
    Timestamp timestamp{0};
    Side side{Side::Buy};
    Order* prev{nullptr};
    Order* next{nullptr};
    LimitLevel* level{nullptr};
};

// ============================================================================
// LimitLevel: FIFO queue of orders at a single price level
// ============================================================================
struct LimitLevel {
    Price price{0};
    Qty total_qty{0};
    uint32_t order_count{0};
    Order* head{nullptr};
    Order* tail{nullptr};

    void append(Order* order) noexcept {
        order->prev = tail;
        order->next = nullptr;
        if (tail) {
            tail->next = order;
        } else {
            head = order;
        }
        tail = order;
        total_qty += order->qty;
        ++order_count;
        order->level = this;
    }

    void remove(Order* order) noexcept {
        if (order->prev) {
            order->prev->next = order->next;
        } else {
            head = order->next;
        }
        if (order->next) {
            order->next->prev = order->prev;
        } else {
            tail = order->prev;
        }
        total_qty -= order->qty;
        --order_count;
        order->prev = nullptr;
        order->next = nullptr;
        order->level = nullptr;
    }

    [[nodiscard]] bool empty() const noexcept {
        return order_count == 0;
    }
};

// ============================================================================
// OrderPool: Pre-allocated contiguous memory arena for Orders
// Guarantee: O(1) allocation/deallocation, 0 heap allocations on hot path
// ============================================================================
class OrderPool {
public:
    explicit OrderPool(size_t capacity = 1'000'000)
        : capacity_(capacity), storage_(capacity) {
        // Initialize free list stack
        for (size_t i = 0; i < capacity_; ++i) {
            storage_[i].next = (i + 1 < capacity_) ? &storage_[i + 1] : nullptr;
        }
        free_head_ = &storage_[0];
    }

    OrderPool(const OrderPool&) = delete;
    OrderPool& operator=(const OrderPool&) = delete;
    OrderPool(OrderPool&&) noexcept = default;
    OrderPool& operator=(OrderPool&&) noexcept = default;

    [[nodiscard]] Order* allocate(OrderId id, Side side, Price price, Qty qty, Timestamp ts) noexcept {
        if (!free_head_) [[unlikely]] {
            return nullptr;
        }
        Order* order = free_head_;
        free_head_ = free_head_->next;
        order->id = id;
        order->side = side;
        order->price = price;
        order->qty = qty;
        order->timestamp = ts;
        order->prev = nullptr;
        order->next = nullptr;
        order->level = nullptr;
        ++allocated_count_;
        return order;
    }

    void deallocate(Order* order) noexcept {
        assert(order != nullptr);
        order->id = 0;
        order->qty = 0;
        order->prev = nullptr;
        order->level = nullptr;
        order->next = free_head_;
        free_head_ = order;
        --allocated_count_;
    }

    [[nodiscard]] size_t allocated_count() const noexcept { return allocated_count_; }
    [[nodiscard]] size_t capacity() const noexcept { return capacity_; }

    void reset() noexcept {
        allocated_count_ = 0;
        for (size_t i = 0; i < capacity_; ++i) {
            storage_[i] = Order{};
            storage_[i].next = (i + 1 < capacity_) ? &storage_[i + 1] : nullptr;
        }
        free_head_ = storage_.empty() ? nullptr : &storage_[0];
    }

private:
    size_t capacity_{0};
    size_t allocated_count_{0};
    std::vector<Order> storage_;
    Order* free_head_{nullptr};
};

// ============================================================================
// FlatIdMap: Open-addressing hash table with linear probing for OrderId -> Order*
// Zero allocation on hot path, superior cache locality over std::unordered_map
// ============================================================================
class FlatIdMap {
public:
    explicit FlatIdMap(size_t capacity = 1'048'576) {
        // Round up capacity to next power of two
        size_t cap = 16;
        while (cap < capacity) cap <<= 1;
        capacity_ = cap;
        mask_ = capacity_ - 1;
        entries_.resize(capacity_, Entry{0, nullptr});
    }

    bool insert(OrderId id, Order* order) noexcept {
        assert(id != 0);
        if (size_ >= (capacity_ * 3) / 4) [[unlikely]] {
            return false; // Load factor limit reached
        }
        size_t idx = hash(id) & mask_;
        while (entries_[idx].id != 0 && entries_[idx].id != TOMBSTONE) {
            if (entries_[idx].id == id) {
                entries_[idx].order = order;
                return true;
            }
            idx = (idx + 1) & mask_;
        }
        entries_[idx].id = id;
        entries_[idx].order = order;
        ++size_;
        return true;
    }

    [[nodiscard]] Order* find(OrderId id) const noexcept {
        if (id == 0 || size_ == 0) return nullptr;
        size_t idx = hash(id) & mask_;
        size_t start = idx;
        while (entries_[idx].id != 0) {
            if (entries_[idx].id == id) {
                return entries_[idx].order;
            }
            idx = (idx + 1) & mask_;
            if (idx == start) break;
        }
        return nullptr;
    }

    bool erase(OrderId id) noexcept {
        if (id == 0 || size_ == 0) return false;
        size_t idx = hash(id) & mask_;
        size_t start = idx;
        while (entries_[idx].id != 0) {
            if (entries_[idx].id == id) {
                entries_[idx].id = TOMBSTONE;
                entries_[idx].order = nullptr;
                --size_;
                return true;
            }
            idx = (idx + 1) & mask_;
            if (idx == start) break;
        }
        return false;
    }

    [[nodiscard]] size_t size() const noexcept { return size_; }

    void clear() noexcept {
        std::fill(entries_.begin(), entries_.end(), Entry{0, nullptr});
        size_ = 0;
    }

    template <typename Fn>
    void for_each(Fn&& fn) const {
        for (const auto& entry : entries_) {
            if (entry.id != 0 && entry.id != TOMBSTONE) {
                fn(entry.id, entry.order);
            }
        }
    }

private:
    struct Entry {
        OrderId id{0};
        Order* order{nullptr};
    };

    static constexpr OrderId TOMBSTONE = std::numeric_limits<OrderId>::max();

    static constexpr uint64_t hash(OrderId x) noexcept {
        x ^= x >> 30;
        x *= 0xbf58476d1ce4e5b9ULL;
        x ^= x >> 27;
        x *= 0x94d049bb133111ebULL;
        x ^= x >> 31;
        return x;
    }

    size_t capacity_{0};
    size_t mask_{0};
    size_t size_{0};
    std::vector<Entry> entries_;
};

// ============================================================================
// IPriceLevelIndex: Abstract interface for price level containers
// ============================================================================
class IPriceLevelIndex {
public:
    virtual ~IPriceLevelIndex() = default;

    [[nodiscard]] virtual LimitLevel* get_or_create_level(Price price) = 0;
    [[nodiscard]] virtual LimitLevel* find_level(Price price) = 0;
    [[nodiscard]] virtual const LimitLevel* find_level(Price price) const = 0;
    virtual void remove_level_if_empty(LimitLevel* level) = 0;

    [[nodiscard]] virtual LimitLevel* best_level() = 0;
    [[nodiscard]] virtual const LimitLevel* best_level() const = 0;
    [[nodiscard]] virtual Price best_price() const = 0;
    [[nodiscard]] virtual bool empty() const = 0;
    [[nodiscard]] virtual size_t level_count() const = 0;
    virtual void get_top_n_levels(size_t n, std::vector<LevelDepth>& out) const = 0;
    virtual void clear() = 0;
};

// ============================================================================
// Version A: MapPriceLevelIndex (std::map backed)
// ============================================================================
template <Side BookSide>
class MapPriceLevelIndex final : public IPriceLevelIndex {
public:
    using Comparator = std::conditional_t<BookSide == Side::Buy,
                                          std::greater<Price>,
                                          std::less<Price>>;

    MapPriceLevelIndex() = default;

    LimitLevel* get_or_create_level(Price price) override {
        auto it = levels_.find(price);
        if (it == levels_.end()) {
            LimitLevel lvl;
            lvl.price = price;
            auto [inserted_it, _] = levels_.emplace(price, lvl);
            return &inserted_it->second;
        }
        return &it->second;
    }

    LimitLevel* find_level(Price price) override {
        auto it = levels_.find(price);
        return (it != levels_.end()) ? &it->second : nullptr;
    }

    const LimitLevel* find_level(Price price) const override {
        auto it = levels_.find(price);
        return (it != levels_.end()) ? &it->second : nullptr;
    }

    void remove_level_if_empty(LimitLevel* level) override {
        if (level && level->empty()) {
            levels_.erase(level->price);
        }
    }

    LimitLevel* best_level() override {
        return levels_.empty() ? nullptr : &levels_.begin()->second;
    }

    const LimitLevel* best_level() const override {
        return levels_.empty() ? nullptr : &levels_.begin()->second;
    }

    Price best_price() const override {
        return levels_.empty() ? INVALID_PRICE : levels_.begin()->first;
    }

    bool empty() const override {
        return levels_.empty();
    }

    size_t level_count() const override {
        return levels_.size();
    }

    void get_top_n_levels(size_t n, std::vector<LevelDepth>& out) const override {
        out.clear();
        size_t count = 0;
        for (auto it = levels_.begin(); it != levels_.end() && count < n; ++it, ++count) {
            out.push_back(LevelDepth{it->second.price, it->second.total_qty, it->second.order_count});
        }
    }

    void clear() override {
        levels_.clear();
    }

private:
    std::map<Price, LimitLevel, Comparator> levels_;
};

// ============================================================================
// Version B: FlatPriceLevelIndex (Flat array around mid with sparse fallback)
// ============================================================================
template <Side BookSide>
class FlatPriceLevelIndex final : public IPriceLevelIndex {
public:
    static constexpr size_t WINDOW_SIZE = 16384; // 16K ticks window (~160 USDT for 0.01 tick)
    static constexpr size_t BITSET_WORDS = WINDOW_SIZE / 64;

    using FallbackComparator = std::conditional_t<BookSide == Side::Buy,
                                                  std::greater<Price>,
                                                  std::less<Price>>;

    FlatPriceLevelIndex() {
        levels_.resize(WINDOW_SIZE);
        bitmap_.resize(BITSET_WORDS, 0);
        clear();
    }

    LimitLevel* get_or_create_level(Price price) override {
        if (!has_anchor_) {
            recenter(price);
        }

        if (is_in_window(price)) {
            size_t idx = static_cast<size_t>(price - base_price_);
            LimitLevel& lvl = levels_[idx];
            if (lvl.price != price) {
                lvl.price = price;
                lvl.total_qty = 0;
                lvl.order_count = 0;
                lvl.head = nullptr;
                lvl.tail = nullptr;
            }
            set_bit(idx);
            update_best_on_insert(price);
            return &lvl;
        }

        // Outside flat window -> sparse map fallback
        auto it = fallback_levels_.find(price);
        if (it == fallback_levels_.end()) {
            LimitLevel lvl;
            lvl.price = price;
            auto [inserted_it, _] = fallback_levels_.emplace(price, lvl);
            update_best_on_insert(price);
            return &inserted_it->second;
        }
        return &it->second;
    }

    LimitLevel* find_level(Price price) override {
        if (has_anchor_ && is_in_window(price)) {
            size_t idx = static_cast<size_t>(price - base_price_);
            if (is_bit_set(idx)) {
                return &levels_[idx];
            }
            return nullptr;
        }
        auto it = fallback_levels_.find(price);
        return (it != fallback_levels_.end()) ? &it->second : nullptr;
    }

    const LimitLevel* find_level(Price price) const override {
        if (has_anchor_ && is_in_window(price)) {
            size_t idx = static_cast<size_t>(price - base_price_);
            if (is_bit_set(idx)) {
                return &levels_[idx];
            }
            return nullptr;
        }
        auto it = fallback_levels_.find(price);
        return (it != fallback_levels_.end()) ? &it->second : nullptr;
    }

    void remove_level_if_empty(LimitLevel* level) override {
        if (!level || !level->empty()) return;

        Price p = level->price;
        if (has_anchor_ && is_in_window(p)) {
            size_t idx = static_cast<size_t>(p - base_price_);
            clear_bit(idx);
        } else {
            fallback_levels_.erase(p);
        }

        if (p == cached_best_price_) {
            recalculate_best();
        }
    }

    LimitLevel* best_level() override {
        if (cached_best_price_ == INVALID_PRICE) return nullptr;
        return find_level(cached_best_price_);
    }

    const LimitLevel* best_level() const override {
        if (cached_best_price_ == INVALID_PRICE) return nullptr;
        return find_level(cached_best_price_);
    }

    Price best_price() const override {
        return cached_best_price_;
    }

    bool empty() const override {
        return cached_best_price_ == INVALID_PRICE;
    }

    size_t level_count() const override {
        size_t count = fallback_levels_.size();
        for (uint64_t w : bitmap_) {
            count += static_cast<size_t>(__builtin_popcountll(w));
        }
        return count;
    }

    void get_top_n_levels(size_t n, std::vector<LevelDepth>& out) const override {
        out.clear();
        if (empty() || n == 0) return;

        // Gather non-empty levels in sorted order
        if constexpr (BookSide == Side::Buy) {
            // Highest price down to lowest
            Price p = cached_best_price_;
            while (p != INVALID_PRICE && out.size() < n) {
                const LimitLevel* lvl = find_level(p);
                if (lvl && !lvl->empty()) {
                    out.push_back(LevelDepth{lvl->price, lvl->total_qty, lvl->order_count});
                }
                p = next_price_down(p);
            }
        } else {
            // Lowest price up to highest
            Price p = cached_best_price_;
            while (p != INVALID_PRICE && out.size() < n) {
                const LimitLevel* lvl = find_level(p);
                if (lvl && !lvl->empty()) {
                    out.push_back(LevelDepth{lvl->price, lvl->total_qty, lvl->order_count});
                }
                p = next_price_up(p);
            }
        }
    }

    void clear() override {
        for (auto& lvl : levels_) {
            lvl = LimitLevel{};
        }
        std::fill(bitmap_.begin(), bitmap_.end(), 0);
        fallback_levels_.clear();
        has_anchor_ = false;
        base_price_ = 0;
        cached_best_price_ = INVALID_PRICE;
    }

private:
    [[nodiscard]] bool is_in_window(Price p) const noexcept {
        return p >= base_price_ && p < base_price_ + static_cast<Price>(WINDOW_SIZE);
    }

    void recenter(Price anchor) noexcept {
        base_price_ = anchor - static_cast<Price>(WINDOW_SIZE / 2);
        has_anchor_ = true;
    }

    void set_bit(size_t idx) noexcept {
        bitmap_[idx / 64] |= (1ULL << (idx % 64));
    }

    void clear_bit(size_t idx) noexcept {
        bitmap_[idx / 64] &= ~(1ULL << (idx % 64));
    }

    [[nodiscard]] bool is_bit_set(size_t idx) const noexcept {
        return (bitmap_[idx / 64] & (1ULL << (idx % 64))) != 0;
    }

    void update_best_on_insert(Price p) noexcept {
        if (cached_best_price_ == INVALID_PRICE) {
            cached_best_price_ = p;
            return;
        }
        if constexpr (BookSide == Side::Buy) {
            if (p > cached_best_price_) cached_best_price_ = p;
        } else {
            if (p < cached_best_price_) cached_best_price_ = p;
        }
    }

    void recalculate_best() noexcept {
        Price candidate_window = INVALID_PRICE;

        if (has_anchor_) {
            if constexpr (BookSide == Side::Buy) {
                // Find highest set bit
                for (int w = static_cast<int>(BITSET_WORDS) - 1; w >= 0; --w) {
                    if (bitmap_[w] != 0) {
                        int leading_zeros = __builtin_clzll(bitmap_[w]);
                        size_t bit_idx = static_cast<size_t>(w) * 64 + (63 - leading_zeros);
                        candidate_window = base_price_ + static_cast<Price>(bit_idx);
                        break;
                    }
                }
            } else {
                // Find lowest set bit
                for (size_t w = 0; w < BITSET_WORDS; ++w) {
                    if (bitmap_[w] != 0) {
                        int trailing_zeros = __builtin_ctzll(bitmap_[w]);
                        size_t bit_idx = w * 64 + trailing_zeros;
                        candidate_window = base_price_ + static_cast<Price>(bit_idx);
                        break;
                    }
                }
            }
        }

        Price candidate_fallback = INVALID_PRICE;
        if (!fallback_levels_.empty()) {
            candidate_fallback = fallback_levels_.begin()->first;
        }

        if (candidate_window == INVALID_PRICE) {
            cached_best_price_ = candidate_fallback;
        } else if (candidate_fallback == INVALID_PRICE) {
            cached_best_price_ = candidate_window;
        } else {
            if constexpr (BookSide == Side::Buy) {
                cached_best_price_ = std::max(candidate_window, candidate_fallback);
            } else {
                cached_best_price_ = std::min(candidate_window, candidate_fallback);
            }
        }
    }

    [[nodiscard]] Price next_price_down(Price current) const noexcept {
        // Return highest price strictly less than current
        Price best_cand = INVALID_PRICE;

        // Check fallback map
        auto it = fallback_levels_.upper_bound(current);
        if (it != fallback_levels_.end()) {
            best_cand = it->first;
        }

        // Check window
        if (has_anchor_ && current > base_price_) {
            size_t max_search_idx = std::min(static_cast<size_t>(current - base_price_ - 1), WINDOW_SIZE - 1);
            int start_word = static_cast<int>(max_search_idx / 64);
            int start_bit = static_cast<int>(max_search_idx % 64);

            for (int w = start_word; w >= 0; --w) {
                uint64_t mask = (w == start_word && start_bit < 63)
                                ? ((1ULL << (start_bit + 1)) - 1)
                                : ~0ULL;
                uint64_t val = bitmap_[w] & mask;
                if (val != 0) {
                    int lz = __builtin_clzll(val);
                    size_t bit_idx = static_cast<size_t>(w) * 64 + (63 - lz);
                    Price p = base_price_ + static_cast<Price>(bit_idx);
                    if (best_cand == INVALID_PRICE || p > best_cand) {
                        best_cand = p;
                    }
                    break;
                }
            }
        }
        return best_cand;
    }

    [[nodiscard]] Price next_price_up(Price current) const noexcept {
        // Return lowest price strictly greater than current
        Price best_cand = INVALID_PRICE;

        // Check fallback map
        auto it = fallback_levels_.upper_bound(current);
        if (it != fallback_levels_.end()) {
            best_cand = it->first;
        }

        // Check window
        if (has_anchor_ && current + 1 < base_price_ + static_cast<Price>(WINDOW_SIZE)) {
            size_t min_search_idx = (current < base_price_) ? 0 : static_cast<size_t>(current - base_price_ + 1);
            size_t start_word = min_search_idx / 64;
            int start_bit = static_cast<int>(min_search_idx % 64);

            for (size_t w = start_word; w < BITSET_WORDS; ++w) {
                uint64_t mask = (w == start_word && start_bit > 0)
                                ? (~0ULL << start_bit)
                                : ~0ULL;
                uint64_t val = bitmap_[w] & mask;
                if (val != 0) {
                    int tz = __builtin_ctzll(val);
                    size_t bit_idx = w * 64 + tz;
                    Price p = base_price_ + static_cast<Price>(bit_idx);
                    if (best_cand == INVALID_PRICE || p < best_cand) {
                        best_cand = p;
                    }
                    break;
                }
            }
        }
        return best_cand;
    }

    std::vector<LimitLevel> levels_;
    std::vector<uint64_t> bitmap_;
    std::map<Price, LimitLevel, FallbackComparator> fallback_levels_;
    Price base_price_{0};
    bool has_anchor_{false};
    Price cached_best_price_{INVALID_PRICE};
};

// ============================================================================
// OrderBook Engine Implementation (Generic over LevelIndex backend)
// ============================================================================
enum class LevelBackendType {
    Map,
    Flat
};

enum class SelfTradePolicy {
    Allow,          // Both orders match (default)
    CancelNewest,   // Taker order is cancelled when it matches own maker
    CancelOldest    // Maker order is cancelled when matched by own taker
};

template <LevelBackendType Backend = LevelBackendType::Flat>
class GenericOrderBook {
public:
    using BidIndex = std::conditional_t<Backend == LevelBackendType::Flat,
                                        FlatPriceLevelIndex<Side::Buy>,
                                        MapPriceLevelIndex<Side::Buy>>;
    using AskIndex = std::conditional_t<Backend == LevelBackendType::Flat,
                                        FlatPriceLevelIndex<Side::Sell>,
                                        MapPriceLevelIndex<Side::Sell>>;

    explicit GenericOrderBook(size_t pool_capacity = 1'000'000, size_t id_map_capacity = 1'048'576)
        : pool_(pool_capacity), id_map_(id_map_capacity) {
        match_buffer_.reserve(64);
    }

    // ------------------------------------------------------------------------
    // Core Operations
    // ------------------------------------------------------------------------

    // add_limit: crosses immediately where marketable; returns matched fills
    const std::vector<Fill>& add_limit(OrderId id, Side side, Price price, Qty qty, Timestamp ts) {
        match_buffer_.clear();
        add_limit_internal(id, side, price, qty, ts, match_buffer_);
        assert_invariants();
        return match_buffer_;
    }

    void add_limit(OrderId id, Side side, Price price, Qty qty, Timestamp ts, std::vector<Fill>& out_fills) {
        out_fills.clear();
        add_limit_internal(id, side, price, qty, ts, out_fills);
        assert_invariants();
    }

    // add_market: crosses opposite book up to available liquidity
    const std::vector<Fill>& add_market(OrderId id, Side side, Qty qty, Timestamp ts) {
        match_buffer_.clear();
        add_market_internal(id, side, qty, ts, match_buffer_);
        assert_invariants();
        return match_buffer_;
    }

    void add_market(OrderId id, Side side, Qty qty, Timestamp ts, std::vector<Fill>& out_fills) {
        out_fills.clear();
        add_market_internal(id, side, qty, ts, out_fills);
        assert_invariants();
    }

    // cancel: cancels order by ID; returns true if order existed and was cancelled
    bool cancel(OrderId id) {
        Order* order = id_map_.find(id);
        if (!order) return false;

        LimitLevel* lvl = order->level;
        assert(lvl != nullptr);
        lvl->remove(order);

        if (order->side == Side::Buy) {
            bids_.remove_level_if_empty(lvl);
        } else {
            asks_.remove_level_if_empty(lvl);
        }

        id_map_.erase(id);
        pool_.deallocate(order);

        assert_invariants();
        return true;
    }

    // modify: reduce keeps queue position; increase or price change = cancel + re-add (loses priority)
    // Documented rule: if new_qty < current_qty, queue priority is retained.
    // If new_qty > current_qty, order is cancelled and appended at tail with new_qty.
    // If new_qty <= 0, order is cancelled.
    bool modify(OrderId id, Qty new_qty, Timestamp ts = 0) {
        if (new_qty <= 0) {
            return cancel(id);
        }

        Order* order = id_map_.find(id);
        if (!order) return false;

        if (new_qty == order->qty) {
            return true;
        }

        if (new_qty < order->qty) {
            // Priority preserved! Simply adjust level total_qty and order qty
            LimitLevel* lvl = order->level;
            assert(lvl != nullptr);
            lvl->total_qty -= (order->qty - new_qty);
            order->qty = new_qty;
            assert_invariants();
            return true;
        } else {
            // Quantity increase: loses priority! Cancel and re-add to tail of level
            Side side = order->side;
            Price price = order->price;
            cancel(id);
            add_limit(id, side, price, new_qty, ts);
            return true;
        }
    }

    // ------------------------------------------------------------------------
    // Queries
    // ------------------------------------------------------------------------

    [[nodiscard]] Price best_bid() const noexcept {
        return bids_.best_price();
    }

    [[nodiscard]] Price best_ask() const noexcept {
        return asks_.best_price();
    }

    [[nodiscard]] bool has_bid() const noexcept {
        return !bids_.empty();
    }

    [[nodiscard]] bool has_ask() const noexcept {
        return !asks_.empty();
    }

    [[nodiscard]] Price spread() const noexcept {
        if (bids_.empty() || asks_.empty()) {
            return INVALID_PRICE;
        }
        return asks_.best_price() - bids_.best_price();
    }

    [[nodiscard]] double mid() const noexcept {
        if (bids_.empty() || asks_.empty()) {
            return 0.0;
        }
        return 0.5 * static_cast<double>(bids_.best_price() + asks_.best_price());
    }

    [[nodiscard]] Price mid_ticks() const noexcept {
        if (bids_.empty() || asks_.empty()) {
            return INVALID_PRICE;
        }
        return (bids_.best_price() + asks_.best_price()) / 2;
    }

    void depth(Side side, size_t n, std::vector<LevelDepth>& out) const {
        if (side == Side::Buy) {
            bids_.get_top_n_levels(n, out);
        } else {
            asks_.get_top_n_levels(n, out);
        }
    }

    [[nodiscard]] std::vector<LevelDepth> depth(Side side, size_t n) const {
        std::vector<LevelDepth> out;
        depth(side, n, out);
        return out;
    }

    [[nodiscard]] Qty volume_at_price(Side side, Price price) const {
        const LimitLevel* lvl = (side == Side::Buy) ? bids_.find_level(price) : asks_.find_level(price);
        return lvl ? lvl->total_qty : 0;
    }

    void clear_level(Side side, Price price) {
        LimitLevel* lvl = (side == Side::Buy) ? bids_.find_level(price) : asks_.find_level(price);
        if (!lvl) return;
        while (lvl->head != nullptr) {
            Order* o = lvl->head;
            lvl->remove(o);
            id_map_.erase(o->id);
            pool_.deallocate(o);
        }
        if (side == Side::Buy) {
            bids_.remove_level_if_empty(lvl);
        } else {
            asks_.remove_level_if_empty(lvl);
        }
        assert_invariants();
    }

    [[nodiscard]] std::optional<OrderInfo> find_order(OrderId id) const noexcept {
        const Order* order = id_map_.find(id);
        if (!order) return std::nullopt;
        return OrderInfo{order->id, order->price, order->qty, order->timestamp, order->side};
    }

    [[nodiscard]] size_t resting_order_count() const noexcept {
        return id_map_.size();
    }

    void clear() {
        bids_.clear();
        asks_.clear();
        id_map_.clear();
        pool_.reset();
        match_buffer_.clear();
    }

    // ------------------------------------------------------------------------
    // Invariant Verification (Debug Assertion)
    // ------------------------------------------------------------------------
    void assert_invariants() const {
#ifndef NDEBUG
        // 1. Book is never crossed
        if (!bids_.empty() && !asks_.empty()) {
            assert(bids_.best_price() < asks_.best_price() && "Book invariant violated: bids crossed asks!");
        }

        // 2. Map orders match level queues
        size_t total_orders_in_levels = 0;
        std::vector<LevelDepth> bid_depths, ask_depths;
        bids_.get_top_n_levels(1000000, bid_depths);
        asks_.get_top_n_levels(1000000, ask_depths);

        auto verify_levels = [&](Side side, const std::vector<LevelDepth>& levels) {
            for (const auto& ld : levels) {
                const LimitLevel* lvl = (side == Side::Buy) ? bids_.find_level(ld.price) : asks_.find_level(ld.price);
                assert(lvl != nullptr);
                assert(lvl->total_qty > 0 && "Level with non-positive quantity exists!");
                assert(lvl->order_count > 0 && "Level with zero order count exists!");

                Qty sum_qty = 0;
                uint32_t count = 0;
                for (Order* curr = lvl->head; curr != nullptr; curr = curr->next) {
                    assert(curr->qty > 0 && "Resting order has zero or negative quantity!");
                    assert(curr->price == ld.price && "Order price does not match level price!");
                    assert(curr->side == side && "Order side does not match book side!");
                    assert(curr->level == lvl && "Order does not point to containing level!");
                    assert(id_map_.find(curr->id) == curr && "Order missing from id_map!");

                    sum_qty += curr->qty;
                    ++count;
                }
                assert(sum_qty == lvl->total_qty && "Level total_qty mismatch!");
                assert(count == lvl->order_count && "Level order_count mismatch!");
                total_orders_in_levels += count;
            }
        };

        verify_levels(Side::Buy, bid_depths);
        verify_levels(Side::Sell, ask_depths);
        assert(total_orders_in_levels == id_map_.size() && "Total orders in levels != id_map size!");
#endif
    }

private:
    void add_limit_internal(OrderId id, Side side, Price price, Qty qty, Timestamp ts, std::vector<Fill>& fills) {
        if (id == 0 || qty <= 0 || price <= 0) [[unlikely]] {
            return; // Invalid order parameters
        }
        if (id_map_.find(id) != nullptr) [[unlikely]] {
            return; // Order with ID already exists
        }

        Qty remaining_qty = qty;

        // Match against opposite book if marketable
        if (side == Side::Buy) {
            while (remaining_qty > 0 && !asks_.empty() && asks_.best_price() <= price) {
                LimitLevel* best_ask_lvl = asks_.best_level();
                match_at_level(best_ask_lvl, id, side, remaining_qty, ts, fills);
                asks_.remove_level_if_empty(best_ask_lvl);
            }
        } else {
            while (remaining_qty > 0 && !bids_.empty() && bids_.best_price() >= price) {
                LimitLevel* best_bid_lvl = bids_.best_level();
                match_at_level(best_bid_lvl, id, side, remaining_qty, ts, fills);
                bids_.remove_level_if_empty(best_bid_lvl);
            }
        }

        // If order not fully filled, rest the remaining quantity on the book
        if (remaining_qty > 0) {
            Order* order = pool_.allocate(id, side, price, remaining_qty, ts);
            assert(order != nullptr && "OrderPool exhausted!");
            id_map_.insert(id, order);

            if (side == Side::Buy) {
                LimitLevel* lvl = bids_.get_or_create_level(price);
                lvl->append(order);
            } else {
                LimitLevel* lvl = asks_.get_or_create_level(price);
                lvl->append(order);
            }
        }
    }

    void add_market_internal(OrderId id, Side side, Qty qty, Timestamp ts, std::vector<Fill>& fills) {
        if (id == 0 || qty <= 0) [[unlikely]] {
            return;
        }

        Qty remaining_qty = qty;
        if (side == Side::Buy) {
            while (remaining_qty > 0 && !asks_.empty()) {
                LimitLevel* best_ask_lvl = asks_.best_level();
                match_at_level(best_ask_lvl, id, side, remaining_qty, ts, fills);
                asks_.remove_level_if_empty(best_ask_lvl);
            }
        } else {
            while (remaining_qty > 0 && !bids_.empty()) {
                LimitLevel* best_bid_lvl = bids_.best_level();
                match_at_level(best_bid_lvl, id, side, remaining_qty, ts, fills);
                bids_.remove_level_if_empty(best_bid_lvl);
            }
        }
    }

    void match_at_level(LimitLevel* level, OrderId taker_id, Side taker_side, Qty& remaining_qty,
                        Timestamp ts, std::vector<Fill>& fills) {
        while (remaining_qty > 0 && level->head != nullptr) {
            Order* maker = level->head;
            Qty fill_qty = std::min(remaining_qty, maker->qty);

            fills.push_back(Fill{
                maker->id,
                taker_id,
                maker->price,
                fill_qty,
                ts,
                taker_side
            });

            remaining_qty -= fill_qty;
            maker->qty -= fill_qty;
            level->total_qty -= fill_qty;

            if (maker->qty == 0) {
                level->remove(maker);
                id_map_.erase(maker->id);
                pool_.deallocate(maker);
            }
        }
    }

    BidIndex bids_;
    AskIndex asks_;
    OrderPool pool_;
    FlatIdMap id_map_;
    std::vector<Fill> match_buffer_;
};

// Aliases
using OrderBookMap = GenericOrderBook<LevelBackendType::Map>;
using OrderBookFlat = GenericOrderBook<LevelBackendType::Flat>;

// Default OrderBook points to FlatPriceLevelIndex (fastest, O(1) level indexing)
using OrderBook = OrderBookFlat;

} // namespace lob
