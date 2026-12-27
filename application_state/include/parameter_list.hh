#pragma once

#include <type_traits>

namespace AS
{

/**
 * @brief A list of parameters, e.g., parameter_list<AS::speed, AS::odometer>
 *
 * Only the types are used, so it doesn't contain any values. The parameters and groups have their
 * list in T::parameters, which is all parameters in a group, or only itself for a parameter.
 */
template <class... T>
struct parameter_list
{
    // Itself, so that a list (e.g., AS::persistent_parameters) can be used as a group
    using parameters = parameter_list<T...>;

    // Class<T...>, e.g., parameter_list<AS::speed>::apply_to<Writer> is Writer<AS::speed>
    template <template <class...> class Class>
    using apply_to = Class<T...>;
};

// Concatenate two lists
template <class... A, class... B>
consteval parameter_list<A..., B...>
operator+(parameter_list<A...>, parameter_list<B...>)
{
    return {};
}

/**
 * @brief The list without the orphans, i.e., the parameters which are in the application state
 *
 * The groups' lists have no orphans, but a parameter's list is the parameter itself.
 */
template <class... T>
consteval auto
present(parameter_list<T...>)
{
    return (parameter_list<> {} + ... +
            std::conditional_t<T::IsPresent(), parameter_list<T>, parameter_list<>> {});
}

/**
 * @brief Class<T...>, with the groups in T... replaced by their parameters, and orphans removed
 *
 * E.g., with the parameters "url" and "id" in the group AS::server,
 *
 *   expand<Writer, AS::speed, AS::server>
 *
 * is Writer<AS::speed, AS::server::url, AS::server::id>. An orphan isn't in the application
 * state, so it's left out, e.g., to have it in a cache which is only used if it's present.
 */
template <template <class...> class Class, class... T>
using expand =
    typename decltype((present(typename T::parameters {}) + ...))::template apply_to<Class>;

} // namespace AS
