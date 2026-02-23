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
// Created by Wangyunlai on 2022/07/05.
//

#include "sql/expr/expression.h"
#include "sql/expr/tuple.h"
#include "sql/expr/arithmetic_operator.hpp"
#include "common/type/date_type.h"

#include <cmath>
#include <cstring>
#include <iomanip>
#include <sstream>

using namespace std;

RC FieldExpr::get_value(const Tuple &tuple, Value &value) const
{
  return tuple.find_cell(TupleCellSpec(table_name(), field_name()), value);
}

bool FieldExpr::equal(const Expression &other) const
{
  if (this == &other) {
    return true;
  }
  if (other.type() != ExprType::FIELD) {
    return false;
  }
  const auto &other_field_expr = static_cast<const FieldExpr &>(other);
  return table_name() == other_field_expr.table_name() && field_name() == other_field_expr.field_name();
}

// TODO: 在进行表达式计算时，`chunk` 包含了所有列，因此可以通过 `field_id` 获取到对应列。
// 后续可以优化成在 `FieldExpr` 中存储 `chunk` 中某列的位置信息。
RC FieldExpr::get_column(Chunk &chunk, Column &column)
{
  if (pos_ != -1) {
    column.reference(chunk.column(pos_));
  } else {
    column.reference(chunk.column(field().meta()->field_id()));
  }
  return RC::SUCCESS;
}

bool ValueExpr::equal(const Expression &other) const
{
  if (this == &other) {
    return true;
  }
  if (other.type() != ExprType::VALUE) {
    return false;
  }
  const auto &other_value_expr = static_cast<const ValueExpr &>(other);
  return value_.compare(other_value_expr.get_value()) == 0;
}

RC ValueExpr::get_value(const Tuple &tuple, Value &value) const
{
  value = value_;
  return RC::SUCCESS;
}

RC ValueExpr::get_column(Chunk &chunk, Column &column)
{
  column.init(value_, chunk.rows());
  return RC::SUCCESS;
}

/////////////////////////////////////////////////////////////////////////////////
CastExpr::CastExpr(unique_ptr<Expression> child, AttrType cast_type) : child_(std::move(child)), cast_type_(cast_type)
{}

CastExpr::~CastExpr() {}

RC CastExpr::cast(const Value &value, Value &cast_value) const
{
  RC rc = RC::SUCCESS;
  if (this->value_type() == value.attr_type()) {
    cast_value = value;
    return rc;
  }
  rc = Value::cast_to(value, cast_type_, cast_value);
  return rc;
}

RC CastExpr::get_value(const Tuple &tuple, Value &result) const
{
  Value value;
  RC rc = child_->get_value(tuple, value);
  if (rc != RC::SUCCESS) {
    return rc;
  }

  return cast(value, result);
}

RC CastExpr::get_column(Chunk &chunk, Column &column)
{
  Column child_column;
  RC rc = child_->get_column(chunk, child_column);
  if (rc != RC::SUCCESS) {
    return rc;
  }
  column.init(cast_type_, child_column.attr_len());
  for (int i = 0; i < child_column.count(); ++i) {
    Value value = child_column.get_value(i);
    Value cast_value;
    rc = cast(value, cast_value);
    if (rc != RC::SUCCESS) {
      return rc;
    }
    column.append_value(cast_value);
  }
  return rc;
}

RC CastExpr::try_get_value(Value &result) const
{
  Value value;
  RC rc = child_->try_get_value(value);
  if (rc != RC::SUCCESS) {
    return rc;
  }

  return cast(value, result);
}

////////////////////////////////////////////////////////////////////////////////

ComparisonExpr::ComparisonExpr(CompOp comp, unique_ptr<Expression> left, unique_ptr<Expression> right)
    : comp_(comp), left_(std::move(left)), right_(std::move(right))
{
}

ComparisonExpr::~ComparisonExpr() {}

RC ComparisonExpr::compare_value(const Value &left, const Value &right, bool &result) const
{
  RC  rc         = RC::SUCCESS;
  if (left.is_null() || right.is_null()) {
    result = false;
    return rc;
  }
  int cmp_result = left.compare(right);
  result         = false;
  switch (comp_) {
    case EQUAL_TO: {
      result = (0 == cmp_result);
    } break;
    case LESS_EQUAL: {
      result = (cmp_result <= 0);
    } break;
    case NOT_EQUAL: {
      result = (cmp_result != 0);
    } break;
    case LESS_THAN: {
      result = (cmp_result < 0);
    } break;
    case GREAT_EQUAL: {
      result = (cmp_result >= 0);
    } break;
    case GREAT_THAN: {
      result = (cmp_result > 0);
    } break;
    default: {
      LOG_WARN("unsupported comparison. %d", comp_);
      rc = RC::INTERNAL;
    } break;
  }

  return rc;
}

RC ComparisonExpr::try_get_value(Value &cell) const
{
  if (left_->type() == ExprType::VALUE && right_->type() == ExprType::VALUE) {
    ValueExpr *  left_value_expr  = static_cast<ValueExpr *>(left_.get());
    ValueExpr *  right_value_expr = static_cast<ValueExpr *>(right_.get());
    const Value &left_cell        = left_value_expr->get_value();
    const Value &right_cell       = right_value_expr->get_value();

    bool value = false;
    RC   rc    = compare_value(left_cell, right_cell, value);
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to compare tuple cells. rc=%s", strrc(rc));
    } else {
      cell.set_boolean(value);
    }
    return rc;
  }

  return RC::INVALID_ARGUMENT;
}

RC ComparisonExpr::get_value(const Tuple &tuple, Value &value) const
{
  Value left_value;
  Value right_value;

  RC rc = left_->get_value(tuple, left_value);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to get value of left expression. rc=%s", strrc(rc));
    return rc;
  }
  rc = right_->get_value(tuple, right_value);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to get value of right expression. rc=%s", strrc(rc));
    return rc;
  }

  bool bool_value = false;

  rc = compare_value(left_value, right_value, bool_value);
  if (rc == RC::SUCCESS) {
    value.set_boolean(bool_value);
  }
  return rc;
}

RC ComparisonExpr::eval(Chunk &chunk, vector<uint8_t> &select)
{
  RC     rc = RC::SUCCESS;
  Column left_column;
  Column right_column;

  rc = left_->get_column(chunk, left_column);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to get value of left expression. rc=%s", strrc(rc));
    return rc;
  }
  rc = right_->get_column(chunk, right_column);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to get value of right expression. rc=%s", strrc(rc));
    return rc;
  }
  if (left_column.attr_type() != right_column.attr_type()) {
    LOG_WARN("cannot compare columns with different types");
    return RC::INTERNAL;
  }
  if (left_column.attr_type() == AttrType::INTS) {
    rc = compare_column<int>(left_column, right_column, select);
  } else if (left_column.attr_type() == AttrType::FLOATS) {
    rc = compare_column<float>(left_column, right_column, select);
  } else if (left_column.attr_type() == AttrType::CHARS) {
    int rows = 0;
    if (left_column.column_type() == Column::Type::CONSTANT_COLUMN) {
      rows = right_column.count();
    } else {
      rows = left_column.count();
    }
    for (int i = 0; i < rows; ++i) {
      Value left_val = left_column.get_value(i);
      Value right_val = right_column.get_value(i);
      bool        result   = false;
      rc                   = compare_value(left_val, right_val, result);
      if (rc != RC::SUCCESS) {
        LOG_WARN("failed to compare tuple cells. rc=%s", strrc(rc));
        return rc;
      }
      select[i] &= result ? 1 : 0;
    }

  } else {
    LOG_WARN("unsupported data type %d", left_column.attr_type());
    return RC::INTERNAL;
  }
  return rc;
}

template <typename T>
RC ComparisonExpr::compare_column(const Column &left, const Column &right, vector<uint8_t> &result) const
{
  RC rc = RC::SUCCESS;

  bool left_const  = left.column_type() == Column::Type::CONSTANT_COLUMN;
  bool right_const = right.column_type() == Column::Type::CONSTANT_COLUMN;
  if (left_const && right_const) {
    compare_result<T, true, true>((T *)left.data(), (T *)right.data(), left.count(), result, comp_);
  } else if (left_const && !right_const) {
    compare_result<T, true, false>((T *)left.data(), (T *)right.data(), right.count(), result, comp_);
  } else if (!left_const && right_const) {
    compare_result<T, false, true>((T *)left.data(), (T *)right.data(), left.count(), result, comp_);
  } else {
    compare_result<T, false, false>((T *)left.data(), (T *)right.data(), left.count(), result, comp_);
  }
  return rc;
}

////////////////////////////////////////////////////////////////////////////////
ConjunctionExpr::ConjunctionExpr(Type type, vector<unique_ptr<Expression>> &children)
    : conjunction_type_(type), children_(std::move(children))
{}

RC ConjunctionExpr::get_value(const Tuple &tuple, Value &value) const
{
  RC rc = RC::SUCCESS;
  if (children_.empty()) {
    value.set_boolean(true);
    return rc;
  }

  Value tmp_value;
  for (const unique_ptr<Expression> &expr : children_) {
    rc = expr->get_value(tuple, tmp_value);
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to get value by child expression. rc=%s", strrc(rc));
      return rc;
    }
    bool bool_value = tmp_value.get_boolean();
    if ((conjunction_type_ == Type::AND && !bool_value) || (conjunction_type_ == Type::OR && bool_value)) {
      value.set_boolean(bool_value);
      return rc;
    }
  }

  bool default_value = (conjunction_type_ == Type::AND);
  value.set_boolean(default_value);
  return rc;
}

////////////////////////////////////////////////////////////////////////////////

ArithmeticExpr::ArithmeticExpr(ArithmeticExpr::Type type, Expression *left, Expression *right)
    : arithmetic_type_(type), left_(left), right_(right)
{}
ArithmeticExpr::ArithmeticExpr(ArithmeticExpr::Type type, unique_ptr<Expression> left, unique_ptr<Expression> right)
    : arithmetic_type_(type), left_(std::move(left)), right_(std::move(right))
{}

bool ArithmeticExpr::equal(const Expression &other) const
{
  if (this == &other) {
    return true;
  }
  if (type() != other.type()) {
    return false;
  }
  auto &other_arith_expr = static_cast<const ArithmeticExpr &>(other);
  return arithmetic_type_ == other_arith_expr.arithmetic_type() && left_->equal(*other_arith_expr.left_) &&
         right_->equal(*other_arith_expr.right_);
}
AttrType ArithmeticExpr::value_type() const
{
  if (!right_) {
    return left_->value_type();
  }

  if ((left_->value_type() == AttrType::INTS) &&
   (right_->value_type() == AttrType::INTS) &&
      arithmetic_type_ != Type::DIV) {
    return AttrType::INTS;
  }

  return AttrType::FLOATS;
}

RC ArithmeticExpr::calc_value(const Value &left_value, const Value &right_value, Value &value) const
{
  RC rc = RC::SUCCESS;

  const AttrType target_type = value_type();
  value.set_type(target_type);
  if (left_value.is_null() || (right_ != nullptr && right_value.is_null())) {
    value.set_null();
    return rc;
  }

  switch (arithmetic_type_) {
    case Type::ADD: {
      Value::add(left_value, right_value, value);
    } break;

    case Type::SUB: {
      Value::subtract(left_value, right_value, value);
    } break;

    case Type::MUL: {
      Value::multiply(left_value, right_value, value);
    } break;

    case Type::DIV: {
      Value::divide(left_value, right_value, value);
    } break;

    case Type::NEGATIVE: {
      Value::negative(left_value, value);
    } break;

    default: {
      rc = RC::INTERNAL;
      LOG_WARN("unsupported arithmetic type. %d", arithmetic_type_);
    } break;
  }
  return rc;
}

template <bool LEFT_CONSTANT, bool RIGHT_CONSTANT>
RC ArithmeticExpr::execute_calc(
    const Column &left, const Column &right, Column &result, Type type, AttrType attr_type) const
{
  RC rc = RC::SUCCESS;
  switch (type) {
    case Type::ADD: {
      if (attr_type == AttrType::INTS) {
        binary_operator<LEFT_CONSTANT, RIGHT_CONSTANT, int, AddOperator>(
            (int *)left.data(), (int *)right.data(), (int *)result.data(), result.capacity());
      } else if (attr_type == AttrType::FLOATS) {
        binary_operator<LEFT_CONSTANT, RIGHT_CONSTANT, float, AddOperator>(
            (float *)left.data(), (float *)right.data(), (float *)result.data(), result.capacity());
      } else {
        rc = RC::UNIMPLEMENTED;
      }
    } break;
    case Type::SUB:
      if (attr_type == AttrType::INTS) {
        binary_operator<LEFT_CONSTANT, RIGHT_CONSTANT, int, SubtractOperator>(
            (int *)left.data(), (int *)right.data(), (int *)result.data(), result.capacity());
      } else if (attr_type == AttrType::FLOATS) {
        binary_operator<LEFT_CONSTANT, RIGHT_CONSTANT, float, SubtractOperator>(
            (float *)left.data(), (float *)right.data(), (float *)result.data(), result.capacity());
      } else {
        rc = RC::UNIMPLEMENTED;
      }
      break;
    case Type::MUL:
      if (attr_type == AttrType::INTS) {
        binary_operator<LEFT_CONSTANT, RIGHT_CONSTANT, int, MultiplyOperator>(
            (int *)left.data(), (int *)right.data(), (int *)result.data(), result.capacity());
      } else if (attr_type == AttrType::FLOATS) {
        binary_operator<LEFT_CONSTANT, RIGHT_CONSTANT, float, MultiplyOperator>(
            (float *)left.data(), (float *)right.data(), (float *)result.data(), result.capacity());
      } else {
        rc = RC::UNIMPLEMENTED;
      }
      break;
    case Type::DIV:
      if (attr_type == AttrType::INTS) {
        binary_operator<LEFT_CONSTANT, RIGHT_CONSTANT, int, DivideOperator>(
            (int *)left.data(), (int *)right.data(), (int *)result.data(), result.capacity());
      } else if (attr_type == AttrType::FLOATS) {
        binary_operator<LEFT_CONSTANT, RIGHT_CONSTANT, float, DivideOperator>(
            (float *)left.data(), (float *)right.data(), (float *)result.data(), result.capacity());
      } else {
        rc = RC::UNIMPLEMENTED;
      }
      break;
    case Type::NEGATIVE:
      if (attr_type == AttrType::INTS) {
        unary_operator<LEFT_CONSTANT, int, NegateOperator>((int *)left.data(), (int *)result.data(), result.capacity());
      } else if (attr_type == AttrType::FLOATS) {
        unary_operator<LEFT_CONSTANT, float, NegateOperator>(
            (float *)left.data(), (float *)result.data(), result.capacity());
      } else {
        rc = RC::UNIMPLEMENTED;
      }
      break;
    default: rc = RC::UNIMPLEMENTED; break;
  }
  if (rc == RC::SUCCESS) {
    result.set_count(result.capacity());
  }
  return rc;
}

RC ArithmeticExpr::get_value(const Tuple &tuple, Value &value) const
{
  RC rc = RC::SUCCESS;

  Value left_value;
  Value right_value;

  rc = left_->get_value(tuple, left_value);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to get value of left expression. rc=%s", strrc(rc));
    return rc;
  }
  if (right_ == nullptr) {
    return calc_value(left_value, right_value, value);
  }
  rc = right_->get_value(tuple, right_value);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to get value of right expression. rc=%s", strrc(rc));
    return rc;
  }
  return calc_value(left_value, right_value, value);
}

RC ArithmeticExpr::get_column(Chunk &chunk, Column &column)
{
  RC rc = RC::SUCCESS;
  if (pos_ != -1) {
    column.reference(chunk.column(pos_));
    return rc;
  }
  Column left_column;
  Column right_column;

  rc = left_->get_column(chunk, left_column);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to get column of left expression. rc=%s", strrc(rc));
    return rc;
  }
  if (right_ == nullptr) {
    right_column.reference(left_column);
    return calc_column(left_column, right_column, column);
  }
  rc = right_->get_column(chunk, right_column);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to get column of right expression. rc=%s", strrc(rc));
    return rc;
  }
  return calc_column(left_column, right_column, column);
}

RC ArithmeticExpr::calc_column(const Column &left_column, const Column &right_column, Column &column) const
{
  RC rc = RC::SUCCESS;

  const AttrType target_type = value_type();
  column.init(target_type, left_column.attr_len(), max(left_column.count(), right_column.count()));
  bool left_const  = left_column.column_type() == Column::Type::CONSTANT_COLUMN;
  bool right_const = right_column.column_type() == Column::Type::CONSTANT_COLUMN;
  if (left_const && right_const) {
    column.set_column_type(Column::Type::CONSTANT_COLUMN);
    rc = execute_calc<true, true>(left_column, right_column, column, arithmetic_type_, target_type);
  } else if (left_const && !right_const) {
    column.set_column_type(Column::Type::NORMAL_COLUMN);
    rc = execute_calc<true, false>(left_column, right_column, column, arithmetic_type_, target_type);
  } else if (!left_const && right_const) {
    column.set_column_type(Column::Type::NORMAL_COLUMN);
    rc = execute_calc<false, true>(left_column, right_column, column, arithmetic_type_, target_type);
  } else {
    column.set_column_type(Column::Type::NORMAL_COLUMN);
    rc = execute_calc<false, false>(left_column, right_column, column, arithmetic_type_, target_type);
  }
  return rc;
}

RC ArithmeticExpr::try_get_value(Value &value) const
{
  RC rc = RC::SUCCESS;

  Value left_value;
  Value right_value;

  rc = left_->try_get_value(left_value);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to get value of left expression. rc=%s", strrc(rc));
    return rc;
  }

  if (right_) {
    rc = right_->try_get_value(right_value);
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to get value of right expression. rc=%s", strrc(rc));
      return rc;
    }
  }

  return calc_value(left_value, right_value, value);
}

////////////////////////////////////////////////////////////////////////////////

UnboundAggregateExpr::UnboundAggregateExpr(const char *aggregate_name, Expression *child)
    : aggregate_name_(aggregate_name), child_(child)
{}

UnboundAggregateExpr::UnboundAggregateExpr(const char *aggregate_name, unique_ptr<Expression> child)
    : aggregate_name_(aggregate_name), child_(std::move(child))
{}

////////////////////////////////////////////////////////////////////////////////
UnboundFunctionExpr::UnboundFunctionExpr(const char *function_name, vector<unique_ptr<Expression>> &&args)
    : function_name_(function_name), args_(std::move(args))
{}

////////////////////////////////////////////////////////////////////////////////
AggregateExpr::AggregateExpr(Type type, Expression *child) : aggregate_type_(type), child_(child) {}

AggregateExpr::AggregateExpr(Type type, unique_ptr<Expression> child) : aggregate_type_(type), child_(std::move(child))
{}

RC AggregateExpr::get_column(Chunk &chunk, Column &column)
{
  RC rc = RC::SUCCESS;
  if (pos_ != -1) {
    column.reference(chunk.column(pos_));
  } else {
    rc = RC::INTERNAL;
  }
  return rc;
}

bool AggregateExpr::equal(const Expression &other) const
{
  if (this == &other) {
    return true;
  }
  if (other.type() != type()) {
    return false;
  }
  const AggregateExpr &other_aggr_expr = static_cast<const AggregateExpr &>(other);
  return aggregate_type_ == other_aggr_expr.aggregate_type() && child_->equal(*other_aggr_expr.child());
}

unique_ptr<Aggregator> AggregateExpr::create_aggregator() const
{
  unique_ptr<Aggregator> aggregator;
  switch (aggregate_type_) {
    case Type::SUM: {
      aggregator = make_unique<SumAggregator>();
      break;
    }
    case Type::COUNT: {
      //printf("create count aggregator\n");
      aggregator = make_unique<CountAggregator>();
      break;
    }
    case Type::AVG: {
      aggregator = make_unique<AvgAggregator>();
      break;
    }
    case Type::MAX: {
      aggregator = make_unique<MaxAggregator>();
      break;
    }
    case Type::MIN: {
      aggregator = make_unique<MinAggregator>();
      break;
    }
    default: {
      ASSERT(false, "unsupported aggregate type");
      break;
    }
  }
  return aggregator;
}

RC AggregateExpr::get_value(const Tuple &tuple, Value &value) const
{
  return tuple.find_cell(TupleCellSpec(name()), value);
}

RC AggregateExpr::try_get_value(Value &value) const
{
  return RC::UNIMPLEMENTED;
}

RC AggregateExpr::type_from_string(const char *type_str, AggregateExpr::Type &type)
{
  RC rc = RC::SUCCESS;
  if (0 == strcasecmp(type_str, "count")) {
    type = Type::COUNT;
  } else if (0 == strcasecmp(type_str, "sum")) {
    type = Type::SUM;
  } else if (0 == strcasecmp(type_str, "avg")) {
    type = Type::AVG;
  } else if (0 == strcasecmp(type_str, "max")) {
    type = Type::MAX;
  } else if (0 == strcasecmp(type_str, "min")) {
    type = Type::MIN;
  } else {
    rc = RC::INVALID_ARGUMENT;
  }
  return rc;
}

bool FunctionExpr::equal(const Expression &other) const
{
  if (this == &other) {
    return true;
  }
  if (other.type() != type()) {
    return false;
  }
  const FunctionExpr &other_func_expr = static_cast<const FunctionExpr &>(other);
  if (function_type_ != other_func_expr.function_type_) {
    return false;
  }
  if (args_.size() != other_func_expr.args_.size()) {
    return false;
  }
  for (size_t i = 0; i < args_.size(); ++i) {
    if (!args_[i]->equal(*other_func_expr.args_[i])) {
      return false;
    }
  }
  return true;
}

static RC format_date_value(const Value &date_val, const Value &fmt_val, string &result)
{
  //printf("I am here in format_date_value\n");
  if (fmt_val.attr_type() != AttrType::CHARS) {
    return RC::INVALID_ARGUMENT;
  }
  int year = 0;
  int month = 0;
  int day = 0;
  if (date_val.attr_type() == AttrType::DATES) {
    year = date_val.get_date_year();
    month = date_val.get_date_month();
    day = date_val.get_date_day();
  } else if (date_val.attr_type() == AttrType::CHARS) {
    const string date_str = date_val.get_string();
    if (sscanf(date_str.c_str(), "%d-%d-%d", &year, &month, &day) != 3 ||
        !DateType::is_valid_date(year, month, day)) {
      return RC::INVALID_ARGUMENT;
    }
  } else {
    return RC::INVALID_ARGUMENT;
  }

  const string fmt = fmt_val.get_string();
  static const char *month_names[] = {"January",
                                      "February",
                                      "March",
                                      "April",
                                      "May",
                                      "June",
                                      "July",
                                      "August",
                                      "September",
                                      "October",
                                      "November",
                                      "December"};

  auto two_digits = [](int v) {
    std::ostringstream ss;
    ss << std::setw(2) << std::setfill('0') << v;
    return ss.str();
  };
  auto four_digits = [](int v) {
    std::ostringstream ss;
    ss << std::setw(4) << std::setfill('0') << v;
    return ss.str();
  };
  auto day_suffix = [](int d) {
    int mod100 = d % 100;
    if (mod100 >= 11 && mod100 <= 13) {
      return string("th");
    }
    switch (d % 10) {
      case 1: return string("st");
      case 2: return string("nd");
      case 3: return string("rd");
      default: return string("th");
    }
  };

  result.clear();
  result.reserve(fmt.size() + 16);
  for (size_t i = 0; i < fmt.size(); ++i) {
    if (fmt[i] == '%' && i + 1 < fmt.size()) {
      char spec = fmt[i + 1];
      switch (spec) {
        case 'Y': result += four_digits(year); break;
        case 'y': result += two_digits(year % 100); break;
        case 'm': result += two_digits(month); break;
        case 'd': result += two_digits(day); break;
        case 'D': result += std::to_string(day) + day_suffix(day); break;
        case 'M':
          if (month >= 1 && month <= 12) {
            result += month_names[month - 1];
          }
          break;
        default: result.push_back(spec); break;
      }
      ++i;
    } else {
      result.push_back(fmt[i]);
    }
  }
  return RC::SUCCESS;
}

static float round_with_scale(float value, int scale)
{
  //printf("I am here value = %f, scale = %d\n", value, scale);
  double epsilon = 1e-3;//处理浮点数误差
  double factor = std::pow(10.0, std::abs(scale));
  
  if (scale >= 0) {
    double result = std::round(static_cast<double>(value) * factor + epsilon) / factor;
    return static_cast<float>(result);
  } else {
    double result = std::round(static_cast<double>(value) / factor + epsilon) * factor;
    return static_cast<float>(result);
  }
}

RC FunctionExpr::get_value(const Tuple &tuple, Value &value) const
{
  vector<Value> arg_values;
  arg_values.resize(args_.size());
  for (size_t i = 0; i < args_.size(); ++i) {
    RC rc = args_[i]->get_value(tuple, arg_values[i]);
    if (rc != RC::SUCCESS) {
      return rc;
    }
  }

  auto is_null_arg = [&]() {
    for (const auto &arg : arg_values) {
      if (arg.is_null()) {
        return true;
      }
    }
    return false;
  };

  if (is_null_arg()) {
    value.set_null(value_type());
    return RC::SUCCESS;
  }

  if (function_type_ == Type::LENGTH) {
    if (arg_values.size() != 1) {
      return RC::INVALID_ARGUMENT;
    }
    const Value &arg = arg_values[0];
    if (arg.attr_type() != AttrType::CHARS) {
      return RC::INVALID_ARGUMENT;
    }
    const char *data = arg.data();
    int         len  = data == nullptr ? 0 : static_cast<int>(strnlen(data, arg.length()));
    value.set_int(len);
    return RC::SUCCESS;
  }

  if (function_type_ == Type::ROUND) {
    if (arg_values.size() != 1 && arg_values.size() != 2) {
      return RC::INVALID_ARGUMENT;
    }
    const Value &arg = arg_values[0];
    if (arg.attr_type() != AttrType::FLOATS) {
      return RC::INVALID_ARGUMENT;
    }
    int scale = 0;
    if (arg_values.size() == 2) {
      if (arg_values[1].attr_type() != AttrType::INTS) {
        return RC::INVALID_ARGUMENT;
      }
      scale = arg_values[1].get_int();
    }
    float rounded = round_with_scale(arg.get_float(), scale);
    value.set_float(rounded);
    return RC::SUCCESS;
  }

  if (function_type_ == Type::DATE_FORMAT) {
    //printf("I am here\n");
    if (arg_values.size() != 2) {
      return RC::INVALID_ARGUMENT;
    }
    const Value &date_val = arg_values[0];
    if (date_val.attr_type() != AttrType::DATES) {
      //return RC::INVALID_ARGUMENT;
      //printf("date_val.attr_type() = %d\n", static_cast<int>(date_val.attr_type()));
    }
    const Value &fmt_val  = arg_values[1];
    string result;
    RC rc = format_date_value(date_val, fmt_val, result);
    if (rc != RC::SUCCESS) {
      return rc;
    }
    value.set_string(result.c_str());
    return RC::SUCCESS;
  }

  return RC::UNIMPLEMENTED;
}

RC FunctionExpr::try_get_value(Value &value) const
{
  vector<Value> arg_values;
  arg_values.resize(args_.size());
  for (size_t i = 0; i < args_.size(); ++i) {
    RC rc = args_[i]->try_get_value(arg_values[i]);
    if (rc != RC::SUCCESS) {
      return rc;
    }
  }

  auto is_null_arg = [&]() {
    for (const auto &arg : arg_values) {
      if (arg.is_null()) {
        return true;
      }
    }
    return false;
  };

  if (is_null_arg()) {
    value.set_null(value_type());
    return RC::SUCCESS;
  }

  if (function_type_ == Type::LENGTH) {
    if (arg_values.size() != 1) {
      return RC::INVALID_ARGUMENT;
    }
    const Value &arg = arg_values[0];
    if (arg.attr_type() != AttrType::CHARS) {
      return RC::INVALID_ARGUMENT;
    }
    const char *data = arg.data();
    int         len  = data == nullptr ? 0 : static_cast<int>(strnlen(data, arg.length()));
    value.set_int(len);
    return RC::SUCCESS;
  }

  if (function_type_ == Type::ROUND) {
    if (arg_values.size() != 1 && arg_values.size() != 2) {
      return RC::INVALID_ARGUMENT;
    }
    const Value &arg = arg_values[0];
    if (arg.attr_type() != AttrType::FLOATS) {
      return RC::INVALID_ARGUMENT;
    }
    int scale = 0;
    if (arg_values.size() == 2) {
      if (arg_values[1].attr_type() != AttrType::INTS) {
        return RC::INVALID_ARGUMENT;
      }
      scale = arg_values[1].get_int();
    }
    float rounded = round_with_scale(arg.get_float(), scale);
    value.set_float(rounded);
    return RC::SUCCESS;
  }

  if (function_type_ == Type::DATE_FORMAT) {
    //printf("I am here in DATE_FORMAT\n");
    if (arg_values.size() != 2) {
      return RC::INVALID_ARGUMENT;
    }
    const Value &date_val = arg_values[0];
    const Value &fmt_val  = arg_values[1];
    string result;
    RC rc = format_date_value(date_val, fmt_val, result);
    if (rc != RC::SUCCESS) {
      return rc;
    }
    value.set_string(result.c_str());
    return RC::SUCCESS;
  }

  return RC::UNIMPLEMENTED;
}

RC FunctionExpr::get_column(Chunk &chunk, Column &column)
{
  vector<Column> arg_columns;
  arg_columns.reserve(args_.size());
  for (auto &arg : args_) {
    Column arg_col;
    RC     rc = arg->get_column(chunk, arg_col);
    if (rc != RC::SUCCESS) {
      return rc;
    }
    arg_columns.emplace_back(std::move(arg_col));
  }

  int rows = chunk.rows();
  if (rows == 0 && !arg_columns.empty()) {
    rows = arg_columns[0].count();
  }

  if (function_type_ == Type::LENGTH) {
    if (arg_columns.size() != 1) {
      return RC::INVALID_ARGUMENT;
    }
    column.init(AttrType::INTS, sizeof(int), rows);
  } else if (function_type_ == Type::ROUND) {
    if (arg_columns.size() != 1 && arg_columns.size() != 2) {
      return RC::INVALID_ARGUMENT;
    }
    column.init(AttrType::FLOATS, sizeof(float), rows);
  } else if (function_type_ == Type::DATE_FORMAT) {
    if (arg_columns.size() != 2) {
      return RC::INVALID_ARGUMENT;
    }
  }

  vector<string> string_results;
  if (function_type_ == Type::DATE_FORMAT) {
    string_results.reserve(rows);
  }

  for (int i = 0; i < rows; ++i) {
    vector<Value> arg_values;
    arg_values.reserve(arg_columns.size());
    for (auto &col : arg_columns) {
      arg_values.emplace_back(col.get_value(i));
    }
    Value result;
    RC rc = RC::SUCCESS;
    if (function_type_ == Type::LENGTH) {
      const Value &arg = arg_values[0];
      if (arg.is_null()) {
        result.set_null(AttrType::INTS);
      } else if (arg.attr_type() != AttrType::CHARS) {
        return RC::INVALID_ARGUMENT;
      } else {
        const char *data = arg.data();
        int         len  = data == nullptr ? 0 : static_cast<int>(strnlen(data, arg.length()));
        result.set_int(len);
      }
    } else if (function_type_ == Type::ROUND) {
      const Value &arg = arg_values[0];
      if (arg.is_null()) {
        result.set_null(AttrType::FLOATS);
      } else if (arg.attr_type() != AttrType::FLOATS) {
        return RC::INVALID_ARGUMENT;
      } else {
        int scale = 0;
        if (arg_values.size() == 2) {
          const Value &scale_val = arg_values[1];
          if (scale_val.is_null()) {
            result.set_null(AttrType::FLOATS);
          } else {
            if (scale_val.attr_type() != AttrType::INTS) {
              return RC::INVALID_ARGUMENT;
            }
            scale = scale_val.get_int();
            float rounded = round_with_scale(arg.get_float(), scale);
            result.set_float(rounded);
          }
        } else {
          float rounded = round_with_scale(arg.get_float(), scale);
          result.set_float(rounded);
        }
      }
    } else if (function_type_ == Type::DATE_FORMAT) {
      if (arg_values[0].is_null() || arg_values[1].is_null()) {
        result.set_null(AttrType::CHARS);
      } else {
        string formatted;
        rc = format_date_value(arg_values[0], arg_values[1], formatted);
        if (rc != RC::SUCCESS) {
          return rc;
        }
        result.set_string(formatted.c_str());
      }
      if (rc != RC::SUCCESS) {
        return rc;
      }
    }

    if (function_type_ == Type::DATE_FORMAT) {
      if (result.is_null()) {
        string_results.emplace_back("");
      } else {
        string_results.emplace_back(result.get_string());
      }
    } else {
      rc = column.append_value(result);
      if (rc != RC::SUCCESS) {
        return rc;
      }
    }
  }

  if (function_type_ == Type::DATE_FORMAT) {
    size_t max_len = 1;
    for (const auto &s : string_results) {
      if (s.size() > max_len) {
        max_len = s.size();
      }
    }
    column.init(AttrType::CHARS, static_cast<int>(max_len), rows);
    for (const auto &s : string_results) {
      Value val;
      val.set_string(s.c_str(), static_cast<int>(s.size()));
      RC rc = column.append_value(val);
      if (rc != RC::SUCCESS) {
        return rc;
      }
    }
  }

  return RC::SUCCESS;
}

RC FunctionExpr::type_from_string(const char *type_str, FunctionExpr::Type &type)
{
  RC rc = RC::SUCCESS;
  if (0 == strcasecmp(type_str, "length")) {
    type = Type::LENGTH;
  } else if (0 == strcasecmp(type_str, "round")) {
    type = Type::ROUND;
  } else if (0 == strcasecmp(type_str, "date_format")) {
    type = Type::DATE_FORMAT;
  } else {
    rc = RC::INVALID_ARGUMENT;
  }
  return rc;
}
