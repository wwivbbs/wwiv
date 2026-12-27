/**************************************************************************/
/*                                                                        */
/*                            WWIV Version 5                              */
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
#ifndef INCLUDED_SDK_MESSAGE_AREA_WWIV_H
#define INCLUDED_SDK_MESSAGE_AREA_WWIV_H

#include "sdk/msgapi/message.h"
#include "sdk/msgapi/message_api.h"
#include "sdk/msgapi/sub_file.h"
#include "sdk/msgapi/type2_text.h"
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace wwiv::sdk::msgapi {

class WWIVMessageApi;

class WWIVMessageAreaHeader : public MessageAreaHeader {
public:
  explicit WWIVMessageAreaHeader(subfile_header_t& header) : header_(header) {}
  WWIVMessageAreaHeader(int ver, uint32_t num_messages);

  [[nodiscard]] const subfile_header_t& header() const { return header_; }
  [[nodiscard]] uint16_t active_message_count() const { return header_.active_message_count; }
  void set_active_message_count(uint16_t active_message_count) {
    header_.active_message_count = active_message_count;
  }
  [[nodiscard]] bool initialized() const { return initialized_; }
  void set_initialized(bool initialized) { initialized_ = initialized; }

  [[nodiscard]] subfile_header_t raw_header() const { return header_; }

private:
  subfile_header_t header_{};
  bool initialized_{true};
};

struct wwiv_parsed_text_fieds {
  std::string from_username;
  std::string date;
  std::string to;
  std::string in_reply_to;
  std::string text;
};

class WWIVMessageArea final : public MessageArea, Type2Text {
public:
  WWIVMessageArea(WWIVMessageApi* api, const subboard_t& sub, 
                  std::filesystem::path sub_filename,
                  std::filesystem::path text_filename, int subnum,
                  std::vector<net::Network> net_networks);
  ~WWIVMessageArea() override;

  // Message Sub Specific Operations
  bool Close() override;
  [[nodiscard]] bool Lock(LockType type) override;
  void Unlock() override;
  std::unique_ptr<MessageAreaHeader> ReadMessageAreaHeader() override;
  // Note: This is not implemented on wwiv.
  void WriteMessageAreaHeader(const MessageAreaHeader& header) override;
  int FindUserMessages(const std::string& user_name) override;
  [[nodiscard]] int number_of_messages() const override;

  // message specific.
  std::optional<Message> ReadMessage(int message_number) override;
  std::optional<MessageHeader> ReadMessageHeader(int message_number) override;
  [[nodiscard]] bool WriteMessageHeader(int message_number, const MessageHeader& header) override;
  std::optional<MessageText> ReadMessageText(int message_number) override;
  bool AddMessage(Message& message, const MessageAreaOptions& options) override;
  [[nodiscard]] size_t network_post_length(const Message& message,
                                           const MessageAreaOptions& options) const override;
  [[nodiscard]] bool has_network_post_limit() const override;
  bool DeleteMessage(int message_number) override;
  bool ResyncMessage(int& message_number, const MessageHeader& header) override;

  [[nodiscard]] Message CreateMessage() override;
  [[nodiscard]] bool Exists(daten_t d, const std::string& title, uint16_t from_system,
                            uint16_t from_user) override;
  [[nodiscard]] const MessageAreaLastRead& last_read() const noexcept override;
  [[nodiscard]] message_anonymous_t anonymous_type() const noexcept override;

  // Adds a post whose text is already saved. Only for the BBS, until it posts with AddMessage.
  [[nodiscard]] bool AddPost(const postrec& post);

private:
  // The sub's file: the one that's locked, or else one that's open as long as this object.
  class OpenSubFile {
  public:
    OpenSubFile(const WWIVMessageArea& area, SubFile::Access access);
    SubFile* operator->() const { return file_; }
    SubFile& operator*() const { return *file_; }

  private:
    std::unique_ptr<SubFile> own_;
    SubFile* file_;
  };

  // The message's text, after the FidoAddr or RE:/BY: lines it needs.
  [[nodiscard]] std::string TextWithAddedLines(const Message& message,
                                               const MessageAreaOptions& options) const;
  // False if the sub is locked only to read. Check this before changing the text.
  [[nodiscard]] bool can_change() const;
  int DeleteExcess();
  // Is one of the last few posts waiting for network validation?
  [[nodiscard]] bool HasPendingNetworkPost() const;
  [[nodiscard]] std::optional<wwiv_parsed_text_fieds> ParseMessageText(const postrec& header, int message_number);

  static constexpr uint8_t STORAGE_TYPE = 2;

  // not owned.  Extra copy of the message API but the
  // WWIV subclass of it.
  WWIVMessageApi* wwiv_api_;
  // The currently opened sub if available.
  const subboard_t sub_;
  // Full path to the *.sub filename.
  const std::filesystem::path sub_filename_;
  // The sub's file while it's locked.
  std::unique_ptr<SubFile> locked_file_;
  LockType lock_type_{LockType::shared};
  const std::vector<net::Network> net_networks_;
  MessageAreaLastRead last_read_;
};

} // namespace

#endif
