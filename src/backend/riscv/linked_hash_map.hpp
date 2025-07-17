#ifndef GEECEECEE_LINKED_HASH_MAP_HPP
#define GEECEECEE_LINKED_HASH_MAP_HPP

#include <unordered_map>
#include <list>
#include <utility>
#include "rv_operand.hpp"

namespace backend { namespace riscv { class RVReg; } }

template <>
struct std::hash<std::pair<backend::riscv::RVReg *, backend::riscv::RVReg *>> {
    std::size_t operator()(const std::pair<backend::riscv::RVReg *, backend::riscv::RVReg *> &p) const noexcept {
        return std::hash<backend::riscv::RVReg *>()(p.first) ^ (std::hash<backend::riscv::RVReg *>()(p.second) << 1);
    }
};

template<typename Key, typename Value>
class LinkedHashMap {
private:
    std::list<std::pair<Key, Value>> order;  // 维护插入顺序
    std::unordered_map<Key, typename std::list<std::pair<Key, Value>>::iterator> lookup;

public:
    // 类型定义
    using iterator = typename std::list<std::pair<Key, Value>>::iterator;
    using const_iterator = typename std::list<std::pair<Key, Value>>::const_iterator;
    using value_type = std::pair<Key, Value>;

    void insert(const Key& key, const Value& value) {
        auto it = lookup.find(key);
        if (it != lookup.end()) {
            order.erase(it->second);  // 如果 key 已存在，先删除旧值
        }
        order.push_back({key, value});
        lookup[key] = --order.end();  // 存储链表迭代器
    }

    Value* find_value(const Key& key) {
        auto it = lookup.find(key);
        return (it != lookup.end()) ? &(it->second->second) : nullptr;
    }

    void erase(const Key& key) {
        auto it = lookup.find(key);
        if (it != lookup.end()) {
            order.erase(it->second);  // 从链表中删除
            lookup.erase(it);        // 从哈希表中删除
        }
    }

    // 按插入顺序遍历
    iterator begin() { return order.begin(); }
    iterator end() { return order.end(); }
    const_iterator begin() const { return order.begin(); }
    const_iterator end() const { return order.end(); }

    // 检查是否包含某个key
    bool contains(const Key& key) const {
        return lookup.find(key) != lookup.end();
    }

    // 获取大小
    size_t size() const {
        return order.size();
    }

    // 清空
    void clear() {
        order.clear();
        lookup.clear();
    }

    // 检查是否为空
    bool empty() const {
        return order.empty();
    }

    // 重载[]操作符，类似std::map的行为
    Value& operator[](const Key& key) {
        auto it = lookup.find(key);
        if (it != lookup.end()) {
            return it->second->second;
        }
        order.push_back({key, Value{}});
        lookup[key] = --order.end();
        return order.back().second;
    }

    // 获取值，如果不存在返回默认值
    Value get(const Key& key, const Value& default_value = Value{}) const {
        auto it = lookup.find(key);
        return (it != lookup.end()) ? it->second->second : default_value;
    }

    // 查找并返回迭代器
    iterator find(const Key& key) {
        auto it = lookup.find(key);
        return (it != lookup.end()) ? it->second : order.end();
    }
    const_iterator find(const Key& key) const {
        auto it = lookup.find(key);
        return (it != lookup.end()) ? it->second : order.end();
    }
};

#endif // GEECEECEE_LINKED_HASH_MAP_HPP

// ===== LinkedHashSet 实现 =====
#ifndef GEECEECEE_LINKED_HASH_SET_HPP
#define GEECEECEE_LINKED_HASH_SET_HPP

#include <unordered_set>
#include <list>

template<typename Key>
class LinkedHashSet {
private:
    std::list<Key> order;  // 维护插入顺序
    std::unordered_map<Key, typename std::list<Key>::iterator> lookup;

public:
    using iterator = typename std::list<Key>::iterator;
    using const_iterator = typename std::list<Key>::const_iterator;

    // 插入元素，若已存在则不重复插入
    void insert(const Key& key) {
        if (lookup.find(key) == lookup.end()) {
            order.push_back(key);
            lookup[key] = --order.end();
        }
    }

    // 查找元素，返回迭代器
    iterator find(const Key& key) {
        auto it = lookup.find(key);
        return (it != lookup.end()) ? it->second : order.end();
    }
    const_iterator find(const Key& key) const {
        auto it = lookup.find(key);
        return (it != lookup.end()) ? it->second : order.end();
    }

    // 删除元素
    void erase(const Key& key) {
        auto it = lookup.find(key);
        if (it != lookup.end()) {
            order.erase(it->second);
            lookup.erase(it);
        }
    }

    // 检查是否包含某个key
    bool contains(const Key& key) const {
        return lookup.find(key) != lookup.end();
    }

    // 获取大小
    size_t size() const {
        return order.size();
    }

    // 清空
    void clear() {
        order.clear();
        lookup.clear();
    }

    // 检查是否为空
    bool empty() const {
        return order.empty();
    }

    // 迭代器
    iterator begin() { return order.begin(); }
    iterator end() { return order.end(); }
    const_iterator begin() const { return order.begin(); }
    const_iterator end() const { return order.end(); }

    bool operator==(const LinkedHashSet& other) const {
        if (this->size() != other.size()) return false;
        // 顺序敏感
        auto it1 = this->begin();
        auto it2 = other.begin();
        for (; it1 != this->end(); ++it1, ++it2) {
            if (!(*it1 == *it2)) return false;
        }
        return true;
    }

    bool operator!=(const LinkedHashSet& other) const {
        return !(*this == other);
    }

    template<typename InputIt>
    void insert(InputIt first, InputIt last) {
        for (; first != last; ++first) {
            insert(*first);
        }
    }
};

#endif // GEECEECEE_LINKED_HASH_SET_HPP