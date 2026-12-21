#ifndef DICT_H
#define DICT_H

#include <concepts>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace cppdict
{
namespace detail
{
    template<typename T1, typename... T2>
    concept any_of = (std::same_as<T1, T2> || ...);
} // namespace detail

namespace // Visitor details
{
    struct values_only_t
    {
    };
    struct all_nodes_t
    {
    };
    template<typename T>
    concept visit_policy = std::same_as<T, values_only_t> or std::same_as<T, all_nodes_t>;

    template<typename T>
    inline constexpr bool is_values_only_v = std::is_same_v<T, values_only_t>;

    template<typename... Ts>
    struct Visitor : Ts...
    {
        using Ts::operator()...;
    };

    template<typename... Ts>
    auto make_visitor(Ts... lambdas)
    {
        return Visitor<Ts...>{lambdas...};
    }

    template<typename visit_policy_t, typename NodeT, typename... Ts>
    void visit_impl(NodeT& node, Ts... lambdas)
    {
        if (node.isNode())
        {
            for (const auto& [_key, child_node] : std::get<typename NodeT::node_t>(node.data))
            {
                auto const& key = _key;
                if (!is_values_only_v<visit_policy_t> or child_node->isValue())
                {
                    std::visit(
                        [key, lambdas...](auto&& value) {
                            using T = std::decay_t<decltype(value)>;
                            if constexpr (NodeT::template is_value_v<T>
                                          or !is_values_only_v<visit_policy_t>)
                                make_visitor(lambdas...)(key, value);
                        },
                        child_node->data);
                }
            }
        }
        else
            throw std::runtime_error("cppdict: can only visit node");
    }
} // namespace

constexpr values_only_t visit_values_only;
constexpr all_nodes_t visit_all_nodes;

template<typename... Types>
struct Dict
{
    using node_ptr     = std::shared_ptr<Dict>;
    using empty_leaf_t = std::monostate;
    using node_t       = std::map<std::string, node_ptr>;
    using data_t       = std::variant<empty_leaf_t, node_t, Types...>;

    template<typename T>
    static constexpr bool is_value_v
        = !std::is_same_v<T, empty_leaf_t> and !std::is_same_v<T, node_t>;


    data_t data = empty_leaf_t{};
#ifndef NDEBUG
    static inline std::string currentKey;
#endif

    Dict()       = default;
    Dict(Dict&&) = default;
    Dict(const Dict& other)
        : data{other.data}
    {
        this->copy_data_();
    }

    Dict& operator=(const Dict& other)
    {
        this->data = other.data;
        this->copy_data_();
        return *this;
    }
    Dict& operator=(Dict&& other) = default;

    Dict& operator[](const std::string& key)
    {
#ifndef NDEBUG
        currentKey = key;
#endif
        if (isNode())
        {
            // std::cout << key << "\n";
            auto& map = std::get<node_t>(data);

            if (std::end(map) == map.find(key))
            {
                map[key] = std::make_shared<Dict>();
            }

            return *std::get<node_t>(data)[key];
        }
        else if (isEmpty())
        {
            data      = node_t{};
            auto& map = std::get<node_t>(data);
            map[key]  = std::make_shared<Dict>();

            return *std::get<node_t>(data)[key];
        }

        throw std::runtime_error("cppdict: invalid key: " + key);
    }


    Dict& operator[](const std::string& key) const
    {
        if (isNode())
        {
            auto& map = std::get<node_t>(data);

            if (std::end(map) == map.find(key))
            {
                throw std::runtime_error("cppdict: invalid key: " + key);
            }

            return *std::get<node_t>(data).at(key);
        }

        throw std::runtime_error("cppdict: invalid key: " + key);
    }


    // exact match for string literals: with only operator[](std::string const&), `dict["key"]`
    // is ambiguous with the built-in `"key"[dict]` when Dict implicitly converts to
    // std::ptrdiff_t (a long / std::int64_t leaf)
    Dict& operator[](const char* key) { return (*this)[std::string{key}]; }
    Dict& operator[](const char* key) const { return (*this)[std::string{key}]; }


    bool isLeaf() const noexcept { return !isNode() && !isEmpty(); }

    bool isNode() const noexcept { return std::holds_alternative<node_t>(data); }

    bool isEmpty() const noexcept { return std::holds_alternative<empty_leaf_t>(data); }

    bool isValue() const noexcept { return !isNode() and !isEmpty(); }

    template<typename T>
        requires detail::any_of<T, Types...>
    Dict& operator=(const T& value)
    {
        data = value;
        return *this;
    }

    template<typename T>
    T& to()
    {
        if (std::holds_alternative<T>(data))
            return std::get<T>(data);

#ifndef NDEBUG
        std::cout << __FILE__ << " " << __LINE__ << " " << currentKey << std::endl;
#endif
        throw std::runtime_error("cppdict: to<T> invalid type");
    }

    template<typename T>
    T& to(T&& defaultValue)
    {
        if (std::holds_alternative<T>(data))
        {
            return std::get<T>(data);
        }
        else if (isEmpty())
        {
            return defaultValue;
        }

#ifndef NDEBUG
        std::cout << __FILE__ << " " << __LINE__ << " " << currentKey << std::endl;
#endif
        throw std::runtime_error("cppdict: not a map or not default");
    }

    template<typename T>
        requires detail::any_of<T, Types...>
    operator T&() const
    {
        return to<T>();
    }

    template<typename T>
        requires detail::any_of<T, Types...>
    operator T&()
    {
        return to<T>();
    }

    bool contains(std::string const key) const noexcept
    {
        return isNode() and std::get<node_t>(data).count(key);
    }

    std::size_t size() const noexcept
    {
        if (isNode())
            return std::size(std::get<node_t>(data));
        if (isEmpty())
            return 0;
        return 1;
    }

    decltype(auto) begin()
    {
        if (isNode())
            return std::begin(std::get<node_t>(data));
        else
            throw std::runtime_error("cppdict: can't iterate this node");
    }

    decltype(auto) begin() const
    {
        if (isNode())
            return std::begin(std::get<node_t>(data));
        else
            throw std::runtime_error("cppdict: can't iterate this node");
    }

    decltype(auto) end()
    {
        if (isNode())
            return std::end(std::get<node_t>(data));
        else
            throw std::runtime_error("cppdict: can't iterate this node");
    }

    decltype(auto) end() const
    {
        if (isNode())
            return std::end(std::get<node_t>(data));
        else
            throw std::runtime_error("cppdict: can't iterate this node");
    }


    template<typename visit_policy_t, typename... Ts>
        requires visit_policy<visit_policy_t>
    void visit(visit_policy_t, Ts... lambdas) const
    {
        visit_impl<visit_policy_t>(*this, std::forward<Ts>(lambdas)...);
    }

    template<typename... Ts>
    void visit(Ts... lambdas) const
    {
        visit_impl<values_only_t>(*this, std::forward<Ts>(lambdas)...);
    }

    template<typename... Ts>
    void visit_leaves(Ts... lambdas) const
    {
        if (isNode())
            for (const auto& [_key, node] : std::get<node_t>(data))
            {
                const auto& key = _key;
                if (node->isNode())
                {
                    node->visit_leaves(std::forward<Ts>(lambdas)...);
                }
                else if (node->isLeaf())
                {
                    std::visit(
                        [key, lambdas...](auto&& value) { make_visitor(lambdas...)(key, value); },
                        node->data);
                }
            }
        else
            throw std::runtime_error("cppdict: can only visit node");
    }



private:
    void copy_data_()
    {
        if (isNode())
        {
            auto& my_data = std::get<node_t>(data);
            for (const auto& [key, value] : my_data)
            {
                my_data[key] = std::make_shared<Dict>(*value.get());
            }
        }
    }
};

namespace detail
{
    auto inline split_string(std::string const& path, char delimiter = '/')
    {
        std::vector<std::string> keys;
        std::string key;
        std::istringstream tokenStream{path};
        while (std::getline(tokenStream, key, delimiter))
            keys.push_back(key);
        return keys;
    }
} // namespace detail



template<typename... Types>
auto& get(std::vector<std::string> const& keys, size_t iKey, Dict<Types...>& currentNode)
{
    if (iKey == keys.size() - 1)
        return currentNode[keys[iKey]];

    return get(keys, iKey + 1, currentNode[keys[iKey]]);
}

template<typename... Types>
std::optional<Dict<Types...>> get(std::vector<std::string> const& keys, size_t iKey,
                                  Dict<Types...> const& currentNode)
{
    if (currentNode.contains(keys[iKey]))
    {
        auto const& next = currentNode[keys[iKey]];
        if (iKey == keys.size() - 1)
            return next;
        return get(keys, ++iKey, next);
    }
    return std::nullopt;
}


template<typename T, template<typename... Types> class Dict, typename... Types>
    requires detail::any_of<std::remove_cvref_t<T>, Types...>
void add(std::vector<std::string> const& keys, T&& value, Dict<Types...>& dict)
{
    auto&& node = get(keys, 0ul, dict);
    node        = std::forward<T>(value);
}

template<typename T, template<typename... Types> class Dict, typename... Types>
    requires detail::any_of<std::remove_cvref_t<T>, Types...>
void add(std::string const& path, T&& value, Dict<Types...>& dict)
{
    add(detail::split_string(path), std::forward<T>(value), dict);
}

template<typename T, typename... Types>
T get_value(Dict<Types...> const& dict, std::vector<std::string> const& paths,
            T const default_value)
{
    if (auto leaf = get(paths, 0, dict))
        return leaf->template to<T>();
    return default_value;
}

template<typename T, typename... Types>
T get_value(Dict<Types...> const& dict, std::string const& path, T const default_value,
            char delimiter = '/')
{
    return get_value(dict, detail::split_string(path, delimiter), default_value);
}


} // namespace cppdict
#endif
