/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

//
// Created by Wangyunlai on 2023/06/25.
//

#include "net/cli_communicator.h"
#include "sql/executor/sql_result.h"
#include "common/lang/string.h"
#include "common/log/log.h"
#include "event/session_event.h"
#include "net/buffered_writer.h"
#include "session/session.h"
#include "common/linereader/line_reader.h"
#include <vector>
#include <string>
#include <algorithm>

#define MAX_MEM_BUFFER_SIZE 8192
#define PORT_DEFAULT 6789

using common::MiniobLineReader;

const std::string LINE_HISTORY_FILE = "./.miniob.history";

RC CliCommunicator::init(int fd, unique_ptr<Session> session, const string &addr)
{
  RC rc = PlainCommunicator::init(fd, std::move(session), addr);
  if (OB_FAIL(rc)) {
    LOG_WARN("fail to init communicator", strrc(rc));
    return rc;
  }

  if (fd == STDIN_FILENO) {
    write_fd_ = STDOUT_FILENO;
    delete writer_;
    writer_ = new BufferedWriter(write_fd_);

    MiniobLineReader::instance().init(LINE_HISTORY_FILE);

    const char delimiter = '\n';
    send_message_delimiter_.assign(1, delimiter);

    fd_ = -1;  // 防止被父类析构函数关闭
  } else {
    rc = RC::INVALID_ARGUMENT;
    LOG_WARN("only stdin supported");
  }
  return rc;
}

RC CliCommunicator::read_event(SessionEvent *&event)
{
  event                  = nullptr;
  const char *prompt_str = "\033[1;35mminiob > \033[0m";
  std::string command    = MiniobLineReader::instance().my_readline(prompt_str);
  if (command.empty()) {
    return RC::SUCCESS;
  }

  if (common::is_blank(command.c_str())) {
    return RC::SUCCESS;
  }

  if (MiniobLineReader::instance().is_exit_command(command)) {
    exit_ = true;
    return RC::SUCCESS;
  }

  event = new SessionEvent(this);
  event->set_query(command);
  return RC::SUCCESS;
}

RC CliCommunicator::write_result(SessionEvent *event, bool &need_disconnect)
{
  SqlResult *sql_result = event->sql_result();
  
  // Color codes
  const char *COLOR_RESET = "\033[0m";
  const char *COLOR_RED = "\033[31m";
  const char *COLOR_GREEN = "\033[32m";
  const char *COLOR_CYAN = "\033[36m";
  const char *COLOR_YELLOW = "\033[33m";

  // Helper to write string with color
  auto write_str = [&](const std::string &s) {
    return writer_->writen(s.c_str(), s.length());
  };

  if (!sql_result || !sql_result->has_operator() || sql_result->return_code() != RC::SUCCESS) {
    // Handle error or non-operator result with color
    std::string msg;
    if (sql_result && !sql_result->state_string().empty()) {
       msg = std::string(COLOR_RED) + strrc(sql_result->return_code()) + " > " + sql_result->state_string() + COLOR_RESET + "\n";
    } else {
       const char *res = (sql_result && RC::SUCCESS == sql_result->return_code()) ? "SUCCESS" : "FAILURE";
       const char *color = (sql_result && RC::SUCCESS == sql_result->return_code()) ? COLOR_GREEN : COLOR_RED;
       msg = std::string(color) + res + COLOR_RESET + "\n";
    }
    if (OB_FAIL(write_str(msg))) return RC::IOERR_WRITE;
    
    if (!need_disconnect) {
      write_debug(event, need_disconnect);
    }
    writer_->flush();
    return RC::SUCCESS;
  }

  RC rc = sql_result->open();
  if (OB_FAIL(rc)) {
    sql_result->close();
    sql_result->set_return_code(rc);
    std::string msg;
    if (!sql_result->state_string().empty()) {
      msg = std::string(COLOR_RED) + strrc(rc) + " > " + sql_result->state_string() + COLOR_RESET + "\n";
    } else {
      msg = std::string(COLOR_RED) + "FAILURE" + COLOR_RESET + "\n";
    }
    write_str(msg);
    if (!need_disconnect) {
      write_debug(event, need_disconnect);
    }
    writer_->flush();
    return RC::SUCCESS;
  }

  const TupleSchema &schema = sql_result->tuple_schema();
  int cell_num = schema.cell_num();

  // If no columns (e.g., INSERT), print SUCCESS
  if (cell_num == 0) {
    sql_result->close();
    std::string msg = std::string(COLOR_GREEN) + "SUCCESS" + COLOR_RESET + "\n";
    if (OB_FAIL(write_str(msg))) return RC::IOERR_WRITE;
    
    if (!need_disconnect) {
      write_debug(event, need_disconnect);
    }
    writer_->flush();
    return RC::SUCCESS;
  }

  // Buffer results for alignment
  std::vector<std::vector<std::string>> rows;
  std::vector<size_t> widths;

  // Initialize widths with header lengths
  for (int i = 0; i < cell_num; i++) {
    const char *alias = schema.cell_at(i).alias();
    std::string s = (alias ? alias : "");
    widths.push_back(s.length());
  }

  // Fetch all rows
  Tuple *tuple = nullptr;
  while (RC::SUCCESS == sql_result->next_tuple(tuple)) {
    std::vector<std::string> row;
    for (int i = 0; i < cell_num; i++) {
      Value val;
      tuple->cell_at(i, val);
      std::string s = val.to_string();
      row.push_back(s);
      if (s.length() > widths[i]) {
        widths[i] = s.length();
      }
    }
    rows.push_back(row);
  }
  sql_result->close();

  // Print Header
  std::string border = std::string(COLOR_CYAN) + "+";
  for (size_t w : widths) {
    border += std::string(w + 2, '-') + "+";
  }
  border += std::string(COLOR_RESET) + "\n";

  if (OB_FAIL(write_str(border))) return RC::IOERR_WRITE;

  std::string header = std::string(COLOR_CYAN) + "|";
  for (int i = 0; i < cell_num; i++) {
    const char *alias_ptr = schema.cell_at(i).alias();
    std::string alias = (alias_ptr ? alias_ptr : "");
    header += std::string(COLOR_YELLOW) + " " + alias + std::string(widths[i] - alias.length(), ' ') + std::string(COLOR_CYAN) + " |";
  }
  header += std::string(COLOR_RESET) + "\n";
  if (OB_FAIL(write_str(header))) return RC::IOERR_WRITE;
  if (OB_FAIL(write_str(border))) return RC::IOERR_WRITE;

  // Print Rows
  for (const auto &row : rows) {
    std::string line = std::string(COLOR_CYAN) + "|";
    for (int i = 0; i < cell_num; i++) {
      line += std::string(COLOR_RESET) + " " + row[i] + std::string(widths[i] - row[i].length(), ' ') + std::string(COLOR_CYAN) + " |";
    }
    line += std::string(COLOR_RESET) + "\n";
    if (OB_FAIL(write_str(line))) return RC::IOERR_WRITE;
  }
  if (OB_FAIL(write_str(border))) return RC::IOERR_WRITE;

  // Write debug info and flush
  if (!need_disconnect) {
    RC rc1 = write_debug(event, need_disconnect);
    if (OB_FAIL(rc1)) {
       LOG_WARN("failed to send debug info to client. rc=%s", strrc(rc1));
    }
  }
  writer_->flush();

  need_disconnect = false;
  return rc;
}

CliCommunicator::~CliCommunicator() { LOG_INFO("Command history saved to %s", LINE_HISTORY_FILE.c_str()); }
