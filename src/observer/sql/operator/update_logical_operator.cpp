#include "sql/operator/update_logical_operator.h"

UpdateLogicalOperator::UpdateLogicalOperator(Table *table, const std::vector<const FieldMeta *> &field_metas, const std::vector<Value> &values)
    : table_(table), field_metas_(field_metas), values_(values)
{}
