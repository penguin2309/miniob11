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
// Created by Wangyunlai on 2022/5/22.
//

#include "sql/stmt/update_stmt.h"
#include "common/log/log.h"
#include "storage/table/table.h"
#include "storage/db/db.h"
#include "sql/parser/expression_binder.h"

UpdateStmt::UpdateStmt(Table *table, const FieldMeta *field_meta, const Value &value, FilterStmt *filter_stmt)
    : table_(table), field_meta_(field_meta), value_(value), filter_stmt_(filter_stmt)
{}

UpdateStmt::~UpdateStmt()
{
  if (filter_stmt_ != nullptr) {
    delete filter_stmt_;
    filter_stmt_ = nullptr;
  }
}

RC UpdateStmt::create(Db *db, const UpdateSqlNode &update, Stmt *&stmt)
{
  if (nullptr == db) {
    LOG_WARN("invalid argument. db is null");
    return RC::INVALID_ARGUMENT;
  }

  const char *table_name = update.relation_name.c_str();
  // check whether the table exists
  Table *table = db->find_table(table_name);
  if (nullptr == table) {
    LOG_WARN("no such table. db=%s, table_name=%s", db->name(), table_name);
    return RC::SCHEMA_TABLE_NOT_EXIST;
  }

  // check whether the field exists
  const char *field_name = update.attribute_name.c_str();
  const TableMeta &table_meta = table->table_meta();
  const FieldMeta *field_meta = table_meta.field(field_name);
  if (nullptr == field_meta) {
    LOG_WARN("no such field. table=%s, field_name=%s", table_name, field_name);
    return RC::SCHEMA_FIELD_NOT_EXIST;
  }

  // create filter stmt
  FilterStmt *filter_stmt = nullptr;
  std::unordered_map<std::string, Table *> table_map;
  table_map.emplace(table->name(), table);

  BinderContext binder_context;
  binder_context.add_table(table);
  ExpressionBinder expression_binder(binder_context);
  unique_ptr<Expression> condition_expr;
  if (update.condition_expression) {
    unique_ptr<Expression> condition(update.condition_expression->copy());
    vector<unique_ptr<Expression>> bound_conditions;
    RC rc = expression_binder.bind_expression(condition, bound_conditions);
    if (OB_FAIL(rc)) {
      LOG_INFO("bind condition expression failed. rc=%s", strrc(rc));
      return rc;
    }
    if (bound_conditions.size() != 1) {
      LOG_WARN("invalid condition expression size: %d", bound_conditions.size());
      return RC::INVALID_ARGUMENT;
    }
    condition_expr = std::move(bound_conditions.front());
  }

  if (condition_expr) {
    RC rc = FilterStmt::create(db, table, &table_map, std::move(condition_expr), filter_stmt);
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to create filter stmt. rc=%d", rc);
      return rc;
    }
  } else if (!update.conditions.empty()) {
    RC rc = FilterStmt::create(db, table, &table_map, update.conditions.data(), update.conditions.size(), filter_stmt);
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to create filter stmt. rc=%d", rc);
      return rc;
    }
  }

  // everything alright
  stmt = new UpdateStmt(table, field_meta, update.value, filter_stmt);
  return RC::SUCCESS;
}
