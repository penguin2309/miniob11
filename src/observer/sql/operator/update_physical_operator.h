#pragma once

#include "sql/operator/physical_operator.h"

class Trx;

class UpdateStmt;

/**
 * @brief 更新物理算子
 * @ingroup PhysicalOperator
 */
class UpdatePhysicalOperator : public PhysicalOperator
{
public:

  UpdatePhysicalOperator(Table *table, const std::vector<const FieldMeta *> &field_metas, const std::vector<Value> &values);

  virtual ~UpdatePhysicalOperator() = default;

  PhysicalOperatorType type() const override { return PhysicalOperatorType::UPDATE; }

  OpType get_op_type() const override { return OpType::UPDATE; }

  RC open(Trx *trx) override;
  RC next() override;
  RC close() override;

  Tuple *current_tuple() override { return nullptr; }

private:
  Table *table_;              // 要更新的表
  std::vector<const FieldMeta *> field_metas_; // 要更新的字段元数据列表
  std::vector<Value> values_; // 更新后的新值列表
  Trx *trx_ = nullptr;        // 当前事务对象
};
