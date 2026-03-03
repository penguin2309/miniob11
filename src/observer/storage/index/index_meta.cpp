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
// Created by Wangyunlai.wyl on 2021/5/18.
//

#include "storage/index/index_meta.h"
#include "common/lang/string.h"
#include "common/log/log.h"
#include "storage/field/field_meta.h"
#include "storage/table/table_meta.h"
#include "json/json.h"

const static Json::StaticString FIELD_NAME("name");
const static Json::StaticString FIELD_FIELD_NAMES("field_names");
const static Json::StaticString FIELD_IS_UNIQUE("is_unique");
RC IndexMeta::init(const char *name, const std::vector<const FieldMeta*> &fields, bool is_unique)
{
  if (common::is_blank(name)) {
    LOG_ERROR("Failed to init index, name is empty.");
    return RC::INVALID_ARGUMENT;
  }

  if (fields.empty()) {
    LOG_ERROR("Failed to init index, fields is empty.");
    return RC::INVALID_ARGUMENT;
  }

  name_ = name;
  fields_.clear();
  for (const FieldMeta *field : fields) {
    fields_.push_back(field->name());
  }
  is_unique_ = is_unique;
  return RC::SUCCESS;
}

void IndexMeta::to_json(Json::Value &json_value) const
{
  json_value[FIELD_NAME] = name_;
  Json::Value fields_array(Json::arrayValue);
  for (const string &f : fields_) {
    fields_array.append(f);
  }
  json_value[FIELD_FIELD_NAMES] = fields_array;
  json_value[FIELD_IS_UNIQUE] = is_unique_;
}

RC IndexMeta::from_json(const TableMeta &table, const Json::Value &json_value, IndexMeta &index)
{
  const Json::Value &name_value   = json_value[FIELD_NAME];
  const Json::Value &fields_value = json_value[FIELD_FIELD_NAMES];
  const Json::Value &is_unique_value = json_value[FIELD_IS_UNIQUE];
  if (!name_value.isString()) {
    LOG_ERROR("Index name is not a string.");
    return RC::INTERNAL;
  }

  if (!fields_value.isArray() || fields_value.empty()) {
    LOG_ERROR("Index fields is not a non-empty array.");
    return RC::INTERNAL;
  }

  if (!is_unique_value.isBool()) {
    LOG_ERROR("Index is_unique is not a bool.");
    return RC::INTERNAL;
  }

  std::vector<const FieldMeta*> fields;
  fields.reserve(fields_value.size());
  for (int i = 0; i < static_cast<int>(fields_value.size()); i++) {
    if (!fields_value[i].isString()) {
      LOG_ERROR("Index field name is not a string.");
      return RC::INTERNAL;
    }
    const char *field_name = fields_value[i].asCString();
    const FieldMeta *field = table.field(field_name);
    if (nullptr == field) {
      LOG_ERROR("Deserialize index [%s]: no such field: %s", name_value.asCString(), field_name);
      return RC::SCHEMA_FIELD_MISSING;
    }
    fields.push_back(field);
  }

  return index.init(name_value.asCString(), fields, is_unique_value.asBool());
}

const char *IndexMeta::name() const { return name_.c_str(); }

void IndexMeta::desc(ostream &os) const
{
  os << "index name=" << name_ << ", fields=";
  for (size_t i = 0; i < fields_.size(); i++) {
    if (i > 0) {
      os << ",";
    }
    os << fields_[i];
  }
}