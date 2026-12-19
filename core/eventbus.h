/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)2020-2022, WWIV Software Services             */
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
#ifndef INCLUDED_CORE_EVENTBUS_H
#define INCLUDED_CORE_EVENTBUS_H

#include "core/log.h"
#include <any>
#include <concepts>
#include <functional>
#include <type_traits>
#include <typeindex>
#include <unordered_map>

namespace wwiv::core {

class EventBus final {
public:
  EventBus() = default;
  EventBus(const EventBus&) = delete;
  EventBus(EventBus&&) = delete;
  EventBus& operator=(const EventBus&) = delete;
  EventBus& operator=(EventBus&&) = delete;
  ~EventBus() = default;

  template<typename T, typename H> void add_handler(H handler) {
    static_assert(!std::is_reference<T>::value, "add_handler: Handler param must not be reference");
    // A handler either takes no arguments or takes the event. mutable: the bus
    // owns its copy of the handler, which may keep state (a mutable lambda).
    if constexpr (std::invocable<H&>) {
      handlers_.emplace(typeid(T), [f = std::move(handler)](const std::any&) mutable { f(); });
    } else {
      handlers_.emplace(typeid(T), [f = std::move(handler)](const std::any& value) mutable {
        f(std::any_cast<T>(value));
      });
    }
  }

  template <typename T, typename M, typename I> void add_handler(M method, I instance) {
    // mutable: an instance passed by value is the bus's own copy, and method
    // may be non-const (as with std::bind).
    handlers_.emplace(typeid(T), [method, instance](const std::any& value) mutable {
      std::invoke(method, instance, std::any_cast<T>(value));
    });
  }

  template <typename T> void invoke() { invoke(T{}); }

  template <typename T> void invoke(const T& event_type) {
    const auto value = std::make_any<T>(event_type);
    auto [first_handler, last_handler] = handlers_.equal_range(typeid(T));
    for (auto it = first_handler; it != last_handler; ++it) {
      try {
        it->second(value);
      } catch (const std::bad_cast& e) {
        LOG(INFO) << e.what();
      }
    }
  }


  std::unordered_multimap<std::type_index, std::function<void(const std::any&)>> handlers_;
};

EventBus& bus();

} // namespace wwiv::core

#endif
