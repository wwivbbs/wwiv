/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*               Copyright (C)2014-2022, WWIV Software Services           */
/*                                                                        */
/*    Licensed  under the  Apache License, Version  2.0 (the "License");  */
/*    you may not use this  file  except in compliance with the License.  */
/*    You may obtain a copy of the License at                             */
/*                                                                        */
/*                http://www.apache.org/licenses/LICENSE-2.0              */
/*                                                                        */
/*    Unless  required  by  applicable  law  or agreed to  in  writing,   */
/*    software  distributed  under  the  License  is  distributed on an   */
/*    "AS IS"  BASIS, WITHOUT  WARRANTIES  OR  CONDITIONS OF ANY  KIND,   */
/*    either  express  or implied.  See  the  License for  the specific   */
/*    language governing permissions and limitations under the License.   */
/*                                                                        */
/**************************************************************************/
#ifndef INCLUDED_CORE_SCOPE_EXIT_H
#define INCLUDED_CORE_SCOPE_EXIT_H

#include <concepts>
#include <type_traits>
#include <utility>

namespace wwiv::core {

/**
 * \short
 * A general-purpose scope guard to call the exit function <void()> when a scope
 * is exited, either by normal exit or an exception being thrown.
 * \note
 * This class is not copyable or assignable, but is movable. It stores F itself,
 * so there is no std::function and no heap allocation. Like
 * std::experimental::scope_exit, which isn't in MSVC.
 *
 * Example use:
 * \code
 *  // We need to call do_cleanup after everything else is done.
 *  auto on_exit = finally([=] { do_cleanup(); });
 *  if (!foo()) {
 *    do_something();
 *    return false;
 *  }
 *  do_something_else();
 *  return true;
 *  \endcode
 */
// F& because the destructor calls the stored fn_, an lvalue.
template <class F>
  requires std::invocable<F&>
class [[nodiscard]] ScopeExit final {
public:
  /** Constructs a scope guard that calls fn when it goes out of scope. */
  explicit ScopeExit(F fn) noexcept(std::is_nothrow_move_constructible_v<F>)
      : fn_(std::move(fn)) {}

  ScopeExit(const ScopeExit&) = delete;
  ScopeExit& operator=(const ScopeExit&) = delete;
  ScopeExit& operator=(ScopeExit&&) = delete;

  // The moved-from guard no longer runs the exit function; this one does.
  ScopeExit(ScopeExit&& other) noexcept(std::is_nothrow_move_constructible_v<F>)
      : fn_(std::move(other.fn_)), active_(std::exchange(other.active_, false)) {}

  ~ScopeExit() {
    if (active_) {
      fn_();
    }
  }

  /** The exit function won't be called. */
  void release() noexcept { active_ = false; }

private:
  F fn_;
  bool active_{true};
};

/** Returns a ScopeExit that calls f when it goes out of scope. */
template <class F> [[nodiscard]] auto finally(F&& f) {
  return ScopeExit<std::decay_t<F>>{std::forward<F>(f)};
}

} // namespace

#endif
