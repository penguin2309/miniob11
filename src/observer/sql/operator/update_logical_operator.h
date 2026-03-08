#pragma once

#include "sql/operator/logical_operator.h"

class FieldMeta;

/**
 * @brief 逻辑算子，用于执行update语句
 * @ingroup LogicalOperator
 */
class UpdateLogicalOperator : public LogicalOperator
{
public:
  UpdateLogicalOperator(Table *table, const std::vector<const FieldMeta *> &field_metas, const std::vector<Value> &values);
  virtual ~UpdateLogicalOperator() = default;

  LogicalOperatorType type() const override { return LogicalOperatorType::UPDATE; }
  OpType              get_op_type() const override { return OpType::LOGICALUPDATE; }
  Table              *table() const { return table_; }
  const std::vector<const FieldMeta *> &field_metas() const { return field_metas_; }
  const std::vector<Value> &values() const { return values_; }

private:
  Table *table_ = nullptr;
  std::vector<const FieldMeta *> field_metas_;
  std::vector<Value> values_;
};