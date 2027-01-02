/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2015-2022, WWIV Software Services             */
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
/**************************************************************************/
#ifndef INCLUDED_SDK_MESSAGE_AREA_H
#define INCLUDED_SDK_MESSAGE_AREA_H

#include "core/wwivport.h"
#include "sdk/msgapi/message.h"
#include <limits>
#include <memory>
#include <optional>
#include <string>

namespace wwiv::sdk::msgapi {

class Message;
class MessageHeader;
class MessageText;

enum class message_anonymous_t {
  anonymous_none,
  anonymous_allowed,
  anonymous_dear_abby,
  anonymous_forced,
  anonymous_real_names_only
};

class MessageAreaHeader {};

// Since message_api.h includes us, we must forward declare.
class MessageApi;

class MessageAreaLastRead {
public:
  MessageAreaLastRead(MessageApi* api, int message_area_number) :
    api_(api), message_area_number_(message_area_number) {}
  virtual ~MessageAreaLastRead() = default;

  [[nodiscard]] uint32_t last_read(int user_number);
  bool set_last_read(int user_number, uint32_t last_read, uint32_t highest_read);
  bool Close();

private:
  MessageApi* api_;
  int message_area_number_;
};

struct MessageAreaOptions {
  /**
   * Is this a new post from this BBS that should go out on the sub's networks?
   *
   * On a sub that needs network validation (anony_val_net), the post is held
   * as pending instead.  The BBS sends it once it is validated.  On any other
   * sub it is sent, and its pending flag is cleared.
   *
   * Leave this false for a post that came in from a network (network2).  Its
   * pending flag is then left as the caller set it.
   *
   * Either way, when a pending post is saved, the sysop gets an SSM unless
   * another post there was already pending.
   */
  bool send_post_to_network{false};

  /**
   * Send the post now even on a sub that needs network validation, as the BBS
   * does for a co-sysop's new (non-reply) post.  Only used when
   * send_post_to_network is true.
   */
  bool skip_network_validation{false};

  /**
   * Add a post that's too long for a WWIVnet network, instead of refusing it.
   * It's kept whole here, and cut to fit where it's sent.  Only used when
   * send_post_to_network is true.
   */
  bool truncate_network_post{false};

  /**
   * Should a RE and BY line be added automatically.  Note tht this
   * will only happen if there is no FTN network for the sub, since
   * the FidoAddr kludge is added in that case instead.
   */
  bool add_re_and_by_line{true};

  /** Delete an old message if this one makes more than max_messages. */
  bool make_room{true};
};

class MessageArea {
public:
  enum class LockType {
    // To read. Changes made under this lock fail. Other nodes may still have to wait to read.
    shared,
    // To read and change. Nobody else can change the area meanwhile.
    exclusive
  };

  explicit MessageArea(MessageApi* api);
  virtual ~MessageArea();
  
  // Message Sub Specific Operations
  virtual bool Close() = 0;
  /**
   * Keeps the area open until Unlock or Close, so that other nodes can't change it between
   * calls and a loop over the messages doesn't open it each time. Without a lock, each call
   * opens and closes the area. If it's already locked, changes the lock to this type.
   *
   * Don't use the same sub from another MessageArea while it's locked: on some systems that
   * waits for this lock.
   */
  [[nodiscard]] virtual bool Lock(LockType type) = 0;
  virtual void Unlock() = 0;
  [[nodiscard]] virtual std::unique_ptr<MessageAreaHeader> ReadMessageAreaHeader() = 0;
  virtual void WriteMessageAreaHeader(const MessageAreaHeader& header) = 0;
  [[nodiscard]] virtual int FindUserMessages(const std::string& user_name) = 0;
  [[nodiscard]] virtual int number_of_messages() const = 0;

  // message specific
  [[nodiscard]] virtual std::optional<Message> ReadMessage(int message_number) = 0;
  /**
   * Reads what the format keeps outside of the message's text. For WWIV that leaves out from,
   * to and in_reply_to, which are lines in the text; use ReadMessage if you need those.
   */
  [[nodiscard]] virtual std::optional<MessageHeader> ReadMessageHeader(int message_number) = 0;
  /**
   * Replaces the header of a message, such as to change its status. Changes only what
   * ReadMessageHeader reads, and not the text.
   */
  [[nodiscard]] virtual bool WriteMessageHeader(int message_number,
                                                const MessageHeader& header) = 0;
  [[nodiscard]] virtual std::optional<MessageText> ReadMessageText(int message_number) = 0;
  /**
   * Adds a message. One without a qscan pointer (last_read) is new: it gets the next one, and is
   * counted in today's posts, and in today's local posts if it's from this BBS (from_system 0).
   *
   * Returns false, saving nothing, for a new post for the
   * network (send_post_to_network) that's too long for a WWIVnet network the
   * sub is on, unless truncate_network_post is set; see network_post_length.
   */
  [[nodiscard]] virtual bool AddMessage(Message& message, const MessageAreaOptions& options) = 0;
  /**
   * How long message will be on the network once AddMessage has added its
   * lines, counted as net::kMaxNetworkPostLength is.
   */
  [[nodiscard]] virtual size_t network_post_length(const Message& message,
                                                   const MessageAreaOptions& options) const = 0;
  /** Is the sub on a network where posts can't be longer than kMaxNetworkPostLength? */
  [[nodiscard]] virtual bool has_network_post_limit() const = 0;
  [[nodiscard]] virtual bool DeleteMessage(int message_number) = 0;
  /**
   * Sets message_number to where the message with this header is now, looking for it from
   * message_number, since messages may have been added or deleted. Returns false if it's gone,
   * with message_number set to a message next to where it was, or 0.
   */
  virtual bool ResyncMessage(int& message_number, const MessageHeader& header) = 0;

  /** Creates a new empty message for this area. */
  [[nodiscard]] virtual Message CreateMessage() = 0;
  [[nodiscard]] virtual bool Exists(daten_t d, const std::string& title, uint16_t from_system, uint16_t from_user) = 0;

  [[nodiscard]] int max_messages() const;
  void set_max_messages(int m) { max_messages_ = m; }

  [[nodiscard]] uint8_t storage_type() const { return storage_type_; }
  void set_storage_type(uint8_t t) { storage_type_ = t; }

  [[nodiscard]] virtual const MessageAreaLastRead& last_read() const noexcept = 0;
  [[nodiscard]] virtual message_anonymous_t anonymous_type() const noexcept = 0;

protected:
  static constexpr uint8_t DEFAULT_WWIV_STORAGE_TYPE = 2;

  // Not owned.
  MessageApi* api_;
  int max_messages_{std::numeric_limits<int>::max()};
  uint8_t storage_type_{DEFAULT_WWIV_STORAGE_TYPE};
};


}  // namespace

#endif
