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
// Created by Wangyunlai on 2024/05/29.
//

#include "common/log/log.h"
#include "common/lang/string.h"
#include "common/lang/ranges.h"
#include "common/type/data_type.h"
#include <climits>
#include "sql/parser/expression_binder.h"
#include "sql/expr/expression_iterator.h"

using namespace common;

void BinderContext::add_table(Table *table, const string &alias)
{
  query_tables_.push_back(table);
  table_aliases_.push_back(alias);
}

Table *BinderContext::find_table(const char *table_name) const
{
  for (size_t i = 0; i < query_tables_.size(); i++) {
    Table *table = query_tables_[i];
    if (0 == strcasecmp(table_name, table->name())) {
      return table;
    }
    const string &alias = table_aliases_[i];
    if (!alias.empty() && 0 == strcasecmp(table_name, alias.c_str())) {
      return table;
    }
  }
  auto pred = [table_name](Table *table) { return 0 == strcasecmp(table_name, table->name()); };
  auto iter = ranges::find_if(query_tables_, pred);
  if (iter == query_tables_.end()) {
    return nullptr;
  }
  return *iter;
}

////////////////////////////////////////////////////////////////////////////////
static void wildcard_fields(Table *table, vector<unique_ptr<Expression>> &expressions)
{
  const TableMeta &table_meta = table->table_meta();
  const int        field_num  = table_meta.field_num();
  for (int i = table_meta.sys_field_num(); i < field_num; i++) {
    Field      field(table, table_meta.field(i));
    FieldExpr *field_expr = new FieldExpr(field);
    field_expr->set_name(field.field_name());
    expressions.emplace_back(field_expr);
  }
}

RC ExpressionBinder::bind_expression(unique_ptr<Expression> &expr, vector<unique_ptr<Expression>> &bound_expressions)
{
  if (nullptr == expr) {
    return RC::SUCCESS;
  }

  switch (expr->type()) {
    case ExprType::STAR: {
      return bind_star_expression(expr, bound_expressions);
    } break;

    case ExprType::UNBOUND_FIELD: {
      return bind_unbound_field_expression(expr, bound_expressions);
    } break;

    case ExprType::UNBOUND_AGGREGATION: {
      return bind_aggregate_expression(expr, bound_expressions);
    } break;

    case ExprType::UNBOUND_FUNCTION: {
      return bind_function_expression(expr, bound_expressions);
    } break;

    case ExprType::FIELD: {
      return bind_field_expression(expr, bound_expressions);
    } break;

    case ExprType::VALUE: {
      return bind_value_expression(expr, bound_expressions);
    } break;

    case ExprType::CAST: {
      return bind_cast_expression(expr, bound_expressions);
    } break;

    case ExprType::COMPARISON: {
      return bind_comparison_expression(expr, bound_expressions);
    } break;

    case ExprType::CONJUNCTION: {
      return bind_conjunction_expression(expr, bound_expressions);
    } break;

    case ExprType::ARITHMETIC: {
      return bind_arithmetic_expression(expr, bound_expressions);
    } break;

    case ExprType::AGGREGATION: {
      ASSERT(false, "shouldn't be here");
    } break;

    default: {
      LOG_WARN("unknown expression type: %d", static_cast<int>(expr->type()));
      return RC::INTERNAL;
    }
  }
  return RC::INTERNAL;
}

RC ExpressionBinder::bind_star_expression(
    unique_ptr<Expression> &expr, vector<unique_ptr<Expression>> &bound_expressions)
{
  if (nullptr == expr) {
    return RC::SUCCESS;
  }

  auto star_expr = static_cast<StarExpr *>(expr.get());

  vector<Table *> tables_to_wildcard;

  const char *table_name = star_expr->table_name();
  if (!is_blank(table_name) && 0 != strcmp(table_name, "*")) {
    Table *table = context_.find_table(table_name);
    if (nullptr == table) {
      LOG_INFO("no such table in from list: %s", table_name);
      return RC::SCHEMA_TABLE_NOT_EXIST;
    }

    tables_to_wildcard.push_back(table);
  } else {
    const vector<Table *> &all_tables = context_.query_tables();
    tables_to_wildcard.insert(tables_to_wildcard.end(), all_tables.begin(), all_tables.end());
  }

  for (Table *table : tables_to_wildcard) {
    wildcard_fields(table, bound_expressions);
  }

  return RC::SUCCESS;
}

RC ExpressionBinder::bind_unbound_field_expression(
    unique_ptr<Expression> &expr, vector<unique_ptr<Expression>> &bound_expressions)
{
  if (nullptr == expr) {
    return RC::SUCCESS;
  }

  auto unbound_field_expr = static_cast<UnboundFieldExpr *>(expr.get());

  const char *table_name = unbound_field_expr->table_name();
  const char *field_name = unbound_field_expr->field_name();

  Table *table = nullptr;
  if (is_blank(table_name)) {
    if (context_.query_tables().size() != 1) {
      LOG_INFO("cannot determine table for field: %s", field_name);
      return RC::SCHEMA_TABLE_NOT_EXIST;
    }

    table = context_.query_tables()[0];
  } else {
    table = context_.find_table(table_name);
    if (nullptr == table) {
      LOG_INFO("no such table in from list: %s", table_name);
      return RC::SCHEMA_TABLE_NOT_EXIST;
    }
  }

  if (0 == strcmp(field_name, "*")) {
    wildcard_fields(table, bound_expressions);
  } else {
    const FieldMeta *field_meta = table->table_meta().field(field_name);
    if (nullptr == field_meta) {
      LOG_INFO("no such field in table: %s.%s", table_name, field_name);
      return RC::SCHEMA_FIELD_MISSING;
    }

    Field      field(table, field_meta);
    FieldExpr *field_expr = new FieldExpr(field);
    field_expr->set_name(field_name);
    bound_expressions.emplace_back(field_expr);
  }

  return RC::SUCCESS;
}

RC ExpressionBinder::bind_field_expression(
    unique_ptr<Expression> &field_expr, vector<unique_ptr<Expression>> &bound_expressions)
{
  bound_expressions.emplace_back(std::move(field_expr));
  return RC::SUCCESS;
}

RC ExpressionBinder::bind_value_expression(
    unique_ptr<Expression> &value_expr, vector<unique_ptr<Expression>> &bound_expressions)
{
  bound_expressions.emplace_back(std::move(value_expr));
  return RC::SUCCESS;
}

RC ExpressionBinder::bind_cast_expression(
    unique_ptr<Expression> &expr, vector<unique_ptr<Expression>> &bound_expressions)
{
  if (nullptr == expr) {
    return RC::SUCCESS;
  }

  auto cast_expr = static_cast<CastExpr *>(expr.get());

  vector<unique_ptr<Expression>> child_bound_expressions;
  unique_ptr<Expression>        &child_expr = cast_expr->child();

  RC rc = bind_expression(child_expr, child_bound_expressions);
  if (rc != RC::SUCCESS) {
    return rc;
  }

  if (child_bound_expressions.size() != 1) {
    LOG_WARN("invalid children number of cast expression: %d", child_bound_expressions.size());
    return RC::INVALID_ARGUMENT;
  }

  unique_ptr<Expression> &child = child_bound_expressions[0];
  if (child.get() == child_expr.get()) {
    return RC::SUCCESS;
  }

  child_expr.reset(child.release());
  bound_expressions.emplace_back(std::move(expr));
  return RC::SUCCESS;
}

RC ExpressionBinder::bind_comparison_expression(
    unique_ptr<Expression> &expr, vector<unique_ptr<Expression>> &bound_expressions)
{
  if (nullptr == expr) {
    return RC::SUCCESS;
  }

  auto comparison_expr = static_cast<ComparisonExpr *>(expr.get());

  vector<unique_ptr<Expression>> child_bound_expressions;
  unique_ptr<Expression>        &left_expr  = comparison_expr->left();
  unique_ptr<Expression>        &right_expr = comparison_expr->right();

  RC rc = bind_expression(left_expr, child_bound_expressions);
  if (rc != RC::SUCCESS) {
    return rc;
  }

  if (child_bound_expressions.size() != 1) {
    LOG_WARN("invalid left children number of comparison expression: %d", child_bound_expressions.size());
    return RC::INVALID_ARGUMENT;
  }

  unique_ptr<Expression> &bound_left = child_bound_expressions[0];
  if (bound_left.get() != left_expr.get()) {
    left_expr.reset(bound_left.release());
  }

  child_bound_expressions.clear();
  rc = bind_expression(right_expr, child_bound_expressions);
  if (rc != RC::SUCCESS) {
    return rc;
  }

  if (child_bound_expressions.size() != 1) {
    LOG_WARN("invalid right children number of comparison expression: %d", child_bound_expressions.size());
    return RC::INVALID_ARGUMENT;
  }

  unique_ptr<Expression> &bound_right = child_bound_expressions[0];
  if (bound_right.get() != right_expr.get()) {
    right_expr.reset(bound_right.release());
  }

  Expression *left_ptr = left_expr.get();
  Expression *right_ptr = right_expr.get();
  if (left_ptr == nullptr || right_ptr == nullptr) {
    LOG_WARN("left or right expression is null in comparison expression");
    return RC::INVALID_ARGUMENT;
  }

  bool left_is_null = left_ptr->type() == ExprType::VALUE &&
                      static_cast<ValueExpr *>(left_ptr)->get_value().is_null();
  bool right_is_null = right_ptr->type() == ExprType::VALUE &&
                       static_cast<ValueExpr *>(right_ptr)->get_value().is_null();
  if (left_is_null || right_is_null) {
    bound_expressions.emplace_back(std::move(expr));
    return RC::SUCCESS;
  }

  bool is_left_numeric = (left_ptr->value_type() == AttrType::INTS || left_ptr->value_type() == AttrType::FLOATS);
  bool is_right_numeric = (right_ptr->value_type() == AttrType::INTS || right_ptr->value_type() == AttrType::FLOATS);
  bool is_left_string = (left_ptr->value_type() == AttrType::CHARS);
  bool is_right_string = (right_ptr->value_type() == AttrType::CHARS);
  bool is_mixed_compare = (is_left_numeric && is_right_string) || (is_left_string && is_right_numeric);

  if (is_left_numeric && is_right_numeric && left_ptr->value_type() != right_ptr->value_type()) {
    if (left_ptr->value_type() == AttrType::INTS && right_ptr->value_type() == AttrType::FLOATS) {
      ExprType left_type = left_ptr->type();
      auto cast_expr = make_unique<CastExpr>(std::move(left_expr), AttrType::FLOATS);
      if (left_type == ExprType::VALUE) {
        Value left_val;
        if (OB_FAIL(rc = cast_expr->try_get_value(left_val))) {
          LOG_WARN("failed to get value from left child", strrc(rc));
          return rc;
        }
        left_expr = make_unique<ValueExpr>(left_val);
      } else {
        left_expr = std::move(cast_expr);
      }
    } else if (left_ptr->value_type() == AttrType::FLOATS && right_ptr->value_type() == AttrType::INTS) {
      ExprType right_type = right_ptr->type();
      auto cast_expr = make_unique<CastExpr>(std::move(right_expr), AttrType::FLOATS);
      if (right_type == ExprType::VALUE) {
        Value right_val;
        if (OB_FAIL(rc = cast_expr->try_get_value(right_val))) {
          LOG_WARN("failed to get value from right child", strrc(rc));
          return rc;
        }
        right_expr = make_unique<ValueExpr>(right_val);
      } else {
        right_expr = std::move(cast_expr);
      }
    }
  } else if (!is_mixed_compare && left_ptr->value_type() != right_ptr->value_type()) {
    auto left_to_right_cost = DataType::type_instance(left_ptr->value_type())->cast_cost(right_ptr->value_type());
    auto right_to_left_cost = DataType::type_instance(right_ptr->value_type())->cast_cost(left_ptr->value_type());
    if (left_to_right_cost <= right_to_left_cost && left_to_right_cost != INT32_MAX) {
      ExprType left_type = left_ptr->type();
      auto cast_expr = make_unique<CastExpr>(std::move(left_expr), right_ptr->value_type());
      if (left_type == ExprType::VALUE) {
        Value left_val;
        if (OB_FAIL(rc = cast_expr->try_get_value(left_val))) {
          LOG_WARN("failed to get value from left child", strrc(rc));
          return rc;
        }
        left_expr = make_unique<ValueExpr>(left_val);
      } else {
        left_expr = std::move(cast_expr);
      }
    } else if (right_to_left_cost < left_to_right_cost && right_to_left_cost != INT32_MAX) {
      ExprType right_type = right_ptr->type();
      auto cast_expr = make_unique<CastExpr>(std::move(right_expr), left_ptr->value_type());
      if (right_type == ExprType::VALUE) {
        Value right_val;
        if (OB_FAIL(rc = cast_expr->try_get_value(right_val))) {
          LOG_WARN("failed to get value from right child", strrc(rc));
          return rc;
        }
        right_expr = make_unique<ValueExpr>(right_val);
      } else {
        right_expr = std::move(cast_expr);
      }
    } else {
      LOG_WARN("unsupported cast from %s to %s", attr_type_to_string(left_ptr->value_type()), attr_type_to_string(right_ptr->value_type()));
      return RC::UNSUPPORTED;
    }
  }

  bound_expressions.emplace_back(std::move(expr));
  return RC::SUCCESS;
}

RC ExpressionBinder::bind_conjunction_expression(
    unique_ptr<Expression> &expr, vector<unique_ptr<Expression>> &bound_expressions)
{
  if (nullptr == expr) {
    return RC::SUCCESS;
  }

  auto conjunction_expr = static_cast<ConjunctionExpr *>(expr.get());

  vector<unique_ptr<Expression>>  child_bound_expressions;
  vector<unique_ptr<Expression>> &children = conjunction_expr->children();

  for (unique_ptr<Expression> &child_expr : children) {
    child_bound_expressions.clear();

    RC rc = bind_expression(child_expr, child_bound_expressions);
    if (rc != RC::SUCCESS) {
      return rc;
    }

    if (child_bound_expressions.size() != 1) {
      LOG_WARN("invalid children number of conjunction expression: %d", child_bound_expressions.size());
      return RC::INVALID_ARGUMENT;
    }

    unique_ptr<Expression> &child = child_bound_expressions[0];
    if (child.get() != child_expr.get()) {
      child_expr.reset(child.release());
    }
  }

  bound_expressions.emplace_back(std::move(expr));

  return RC::SUCCESS;
}

RC ExpressionBinder::bind_arithmetic_expression(
    unique_ptr<Expression> &expr, vector<unique_ptr<Expression>> &bound_expressions)
{
  if (nullptr == expr) {
    return RC::SUCCESS;
  }

  auto arithmetic_expr = static_cast<ArithmeticExpr *>(expr.get());

  vector<unique_ptr<Expression>> child_bound_expressions;
  unique_ptr<Expression>        &left_expr  = arithmetic_expr->left();
  unique_ptr<Expression>        &right_expr = arithmetic_expr->right();

  RC rc = bind_expression(left_expr, child_bound_expressions);
  if (OB_FAIL(rc)) {
    return rc;
  }

  if (child_bound_expressions.size() != 1) {
    LOG_WARN("invalid left children number of comparison expression: %d", child_bound_expressions.size());
    return RC::INVALID_ARGUMENT;
  }

  unique_ptr<Expression> &left = child_bound_expressions[0];
  if (left.get() != left_expr.get()) {
    left_expr.reset(left.release());
  }

  if (right_expr == nullptr) {
    bound_expressions.emplace_back(std::move(expr));
    return RC::SUCCESS;
  }

  child_bound_expressions.clear();
  rc = bind_expression(right_expr, child_bound_expressions);
  if (OB_FAIL(rc)) {
    return rc;
  }

  if (child_bound_expressions.size() != 1) {
    LOG_WARN("invalid right children number of comparison expression: %d", child_bound_expressions.size());
    return RC::INVALID_ARGUMENT;
  }

  unique_ptr<Expression> &right = child_bound_expressions[0];
  if (right.get() != right_expr.get()) {
    right_expr.reset(right.release());
  }

  bound_expressions.emplace_back(std::move(expr));
  return RC::SUCCESS;
}

RC check_aggregate_expression(AggregateExpr &expression)
{
  // 必须有一个子表达式
  Expression *child_expression = expression.child().get();
  if (nullptr == child_expression) {
    LOG_WARN("child expression of aggregate expression is null");
    return RC::INVALID_ARGUMENT;
  }

  // 校验数据类型与聚合类型是否匹配
  AggregateExpr::Type aggregate_type   = expression.aggregate_type();
  AttrType            child_value_type = child_expression->value_type();
  switch (aggregate_type) {
    case AggregateExpr::Type::SUM:
    case AggregateExpr::Type::AVG: {
      // 仅支持数值类型
      if (!is_numerical_type(child_value_type)) {
        LOG_WARN("invalid child value type for aggregate expression: %d", static_cast<int>(child_value_type));
        return RC::INVALID_ARGUMENT;
      }
    } break;

    case AggregateExpr::Type::COUNT:
    case AggregateExpr::Type::MAX:
    case AggregateExpr::Type::MIN: {
      // 任何类型都支持
    } break;
  }

  // 子表达式中不能再包含聚合表达式
  function<RC(unique_ptr<Expression>&)> check_aggregate_expr = [&](unique_ptr<Expression> &expr) -> RC {
    RC rc = RC::SUCCESS;
    if (expr->type() == ExprType::AGGREGATION) {
      LOG_WARN("aggregate expression cannot be nested");
      return RC::INVALID_ARGUMENT;
    }
    rc = ExpressionIterator::iterate_child_expr(*expr, check_aggregate_expr);
    return rc;
  };

  RC rc = ExpressionIterator::iterate_child_expr(expression, check_aggregate_expr);

  return rc;
}

RC ExpressionBinder::bind_aggregate_expression(
    unique_ptr<Expression> &expr, vector<unique_ptr<Expression>> &bound_expressions)
{
  if (nullptr == expr) {
    return RC::SUCCESS;
  }

  auto unbound_aggregate_expr = static_cast<UnboundAggregateExpr *>(expr.get());
  const char *aggregate_name = unbound_aggregate_expr->aggregate_name();
  AggregateExpr::Type aggregate_type;
  RC rc = AggregateExpr::type_from_string(aggregate_name, aggregate_type);
  if (OB_FAIL(rc)) {
    LOG_WARN("invalid aggregate name: %s", aggregate_name);
    return rc;
  }

  unique_ptr<Expression>        &child_expr = unbound_aggregate_expr->child();
  vector<unique_ptr<Expression>> child_bound_expressions;
  //printf("aggregate_type: %d\n", static_cast<int>(aggregate_type));
  if (child_expr->type() == ExprType::STAR && aggregate_type == AggregateExpr::Type::COUNT) {
    ValueExpr *value_expr = new ValueExpr(Value(1));
    child_expr.reset(value_expr);
  } else {
    rc = bind_expression(child_expr, child_bound_expressions);
    if (OB_FAIL(rc)) {
      return rc;
    }

    if (child_bound_expressions.size() != 1) {
      LOG_WARN("invalid children number of aggregate expression: %d", child_bound_expressions.size());
      return RC::INVALID_ARGUMENT;
    }

    if (child_bound_expressions[0].get() != child_expr.get()) {
      child_expr.reset(child_bound_expressions[0].release());
    }
  }

  auto aggregate_expr = make_unique<AggregateExpr>(aggregate_type, std::move(child_expr));
  aggregate_expr->set_name(unbound_aggregate_expr->name());
  rc = check_aggregate_expression(*aggregate_expr);
  if (OB_FAIL(rc)) {
    return rc;
  }
  //printf("I am now here\n");
  bound_expressions.emplace_back(std::move(aggregate_expr));
  return RC::SUCCESS;
}

RC ExpressionBinder::bind_function_expression(
    unique_ptr<Expression> &expr, vector<unique_ptr<Expression>> &bound_expressions)
{
  if (nullptr == expr) {
    return RC::SUCCESS;
  }

  auto unbound_function_expr = static_cast<UnboundFunctionExpr *>(expr.get());
  const char *function_name = unbound_function_expr->function_name();
  FunctionExpr::Type function_type;
  RC rc = FunctionExpr::type_from_string(function_name, function_type);
  if (OB_FAIL(rc)) {
    LOG_WARN("invalid function name: %s", function_name);
    return rc;
  }

  vector<unique_ptr<Expression>> args = std::move(unbound_function_expr->args());
  vector<unique_ptr<Expression>> bound_args;

  for (auto &arg : args) {
    rc = bind_expression(arg, bound_args);
    if (OB_FAIL(rc)) {
      return rc;
    }
  }

  if (bound_args.size() != args.size()) {
    LOG_WARN("invalid children number of function expression: %d", bound_args.size());
    return RC::INVALID_ARGUMENT;
  }

  if (function_type == FunctionExpr::Type::LENGTH) {
    if (bound_args.size() != 1) {
      LOG_WARN("invalid argument number for length: %d", bound_args.size());
      return RC::INVALID_ARGUMENT;
    }
    if (bound_args[0]->value_type() != AttrType::CHARS) {
      LOG_WARN("invalid argument type for length: %d", static_cast<int>(bound_args[0]->value_type()));
      return RC::INVALID_ARGUMENT;
    }
  } else if (function_type == FunctionExpr::Type::ROUND) {
    if (bound_args.size() != 1 && bound_args.size() != 2) {
      LOG_WARN("invalid argument number for round: %d", bound_args.size());
      return RC::INVALID_ARGUMENT;
    }
    if (bound_args[0]->value_type() != AttrType::FLOATS) {
      LOG_WARN("invalid argument type for round: %d", static_cast<int>(bound_args[0]->value_type()));
      return RC::INVALID_ARGUMENT;
    }
    if (bound_args.size() == 2 && bound_args[1]->value_type() != AttrType::INTS) {
      LOG_WARN("invalid argument type for round scale: %d", static_cast<int>(bound_args[1]->value_type()));
      return RC::INVALID_ARGUMENT;
    }
  } else if (function_type == FunctionExpr::Type::DATE_FORMAT) {
    if (bound_args.size() != 2) {
      LOG_WARN("invalid argument number for date_format: %d", bound_args.size());
      return RC::INVALID_ARGUMENT;
    }
    AttrType date_type = bound_args[0]->value_type();
    if (date_type != AttrType::DATES && date_type != AttrType::CHARS) {
      LOG_WARN("invalid argument type for date_format date: %d", static_cast<int>(date_type));
      return RC::INVALID_ARGUMENT;
    }
    if (bound_args[1]->value_type() != AttrType::CHARS) {
      LOG_WARN("invalid argument type for date_format format: %d", static_cast<int>(bound_args[1]->value_type()));
      return RC::INVALID_ARGUMENT;
    }
  }
  //printf("I am here in bind_function_expression\n");
  auto function_expr = make_unique<FunctionExpr>(function_type, std::move(bound_args));
  function_expr->set_name(unbound_function_expr->name());
  bound_expressions.emplace_back(std::move(function_expr));
  return RC::SUCCESS;
}
