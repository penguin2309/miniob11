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

  UpdatePhysicalOperator(Table *table, const FieldMeta *field_meta, const Value &value);

  virtual ~UpdatePhysicalOperator() = default;

  PhysicalOperatorType type() const override { return PhysicalOperatorType::UPDATE; }

  OpType get_op_type() const override { return OpType::UPDATE; }

  RC open(Trx *trx) override;
  RC next() override;
  RC close() override;

  Tuple *current_tuple() override { return nullptr; }

private:
  Table *table_;              // 要更新的表
  const FieldMeta *field_meta_; // 要更新的字段元数据
  Value value_;               // 更新后的新值
  Trx *trx_ = nullptr;        // 当前事务对象
};
