#include "sql/operator/update_physical_operator.h"
#include "sql/stmt/update_stmt.h"
#include "storage/table/table.h"
#include "storage/trx/trx.h"
#include "common/log/log.h"
#include <cstring>
using namespace std;



RC UpdatePhysicalOperator::next() { return RC::RECORD_EOF; }

RC UpdatePhysicalOperator::close() { return RC::SUCCESS; }

UpdatePhysicalOperator::UpdatePhysicalOperator(Table *table, const std::vector<const FieldMeta *> &field_metas, const std::vector<Value> &values)
    : table_(table), field_metas_(field_metas), values_(values)
{}


RC UpdatePhysicalOperator::open(Trx *trx)
{
  if (children_.empty()) {
    return RC::SUCCESS;
  }

  unique_ptr<PhysicalOperator> &child = children_[0];

  RC rc = child->open(trx);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to open child operator: %s", strrc(rc));
    return rc;
  } 
  //printf("UpdatePhysicalOperator::open\n");
  trx_ = trx;
  vector<Record> records_;
  while (OB_SUCC(rc = child->next())) {
    Tuple *tuple = child->current_tuple();
    if (nullptr == tuple) {
      LOG_WARN("failed to get current record: %s", strrc(rc));
      return rc;
    }

    RowTuple *row_tuple = static_cast<RowTuple *>(tuple);
    Record   &record    = row_tuple->record();
    
    // Deep copy the record because the data in record might be invalid after child closed
    Record saved_record;
    saved_record.set_rid(record.rid());
    saved_record.set_key(record.key());
    rc = saved_record.new_record(record.len());
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to allocate memory for record. rc=%s", strrc(rc));
      return rc;
    }
    memcpy(saved_record.data(), record.data(), record.len());
    
    records_.emplace_back(std::move(saved_record));
  }
  //printf("records_ size: %ld\n", records_.size());
  child->close();

  // 预检查：生成所有新记录，检查是否有重复
  vector<Record> new_records;
  new_records.reserve(records_.size());
  
  for (Record &old_record : records_) {
    // 创建新记录
    Record new_record;
    new_record.set_rid(old_record.rid());
    new_record.set_key(old_record.key());
    rc = new_record.new_record(old_record.len());
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to allocate memory for new record. rc=%s", strrc(rc));
      return rc;
    }
    memcpy(new_record.data(), old_record.data(), old_record.len());
    
    // 修改所有指定字段的值
    for (size_t i = 0; i < field_metas_.size(); i++) {
      const FieldMeta *field_meta = field_metas_[i];
      const Value &value = values_[i];
      char *record_data = new_record.data(); 
      char *field_ptr = record_data + field_meta->offset();
      
      if (field_meta->type() == AttrType::CHARS) {
        const char *src_data = value.data();
        int src_len = value.length();
        int dest_len = field_meta->len();
        int copy_len = (src_len < dest_len) ? src_len : dest_len;
        memcpy(field_ptr, src_data, copy_len);
        if (copy_len < dest_len) {
          memset(field_ptr + copy_len, 0, dest_len - copy_len);
        }
      } 
      else if (field_meta->type() == AttrType::DATES) {
        if (value.attr_type() == AttrType::CHARS) {
          Value date_value;
          RC rc = Value::cast_to(value, AttrType::DATES, date_value);
          if (rc != RC::SUCCESS) {
            LOG_WARN("failed to cast string to date. rc=%s", strrc(rc));
            return rc;
          }
          memcpy(field_ptr, date_value.data(), field_meta->len());
        } 
        else {
          memcpy(field_ptr, value.data(), field_meta->len());
        }
      } 
      else {
        memcpy(field_ptr, value.data(), field_meta->len());
      }
    }
    
    new_records.emplace_back(std::move(new_record));
  }
  
  // 检查是否与唯一索引冲突
  // 只有当更新的字段包含某个唯一索引的所有字段时，才需要检查
  const TableMeta &table_meta = table_->table_meta();
  bool need_check_unique = false;
  
  // 遍历所有索引，找出与更新字段匹配的唯一索引
  for (int i = 0; i < table_meta.index_num(); i++) {
    const IndexMeta *index_meta = table_meta.index(i);
    if (!index_meta->is_unique()) {
      continue;  // 只检查唯一索引
    }
    
    // 检查该唯一索引的所有字段是否都在更新字段中
    const auto &index_fields = index_meta->fields_meta();
    bool all_fields_in_update = true;
    for (const auto &idx_field_name : index_fields) {
      bool found = false;
      for (const auto *update_field : field_metas_) {
        if (update_field->name() == idx_field_name) {
          found = true;
          break;
        }
      }
      if (!found) {
        all_fields_in_update = false;
        break;
      }
    }
    
    if (all_fields_in_update) {
      need_check_unique = true;
      break;
    }
  }
  
  // 只有需要检查唯一索引时，才检查新记录之间是否有重复
  if (need_check_unique) {
    for (size_t i = 0; i < new_records.size(); i++) {
      for (size_t j = i + 1; j < new_records.size(); j++) {
        bool same = true;
        for (const auto *field_meta : field_metas_) {
          if (memcmp(new_records[i].data() + field_meta->offset(),
                     new_records[j].data() + field_meta->offset(),
                     field_meta->len()) != 0) {
            same = false;
            break;
          }
        }
        if (same) {
          LOG_WARN("duplicate key detected in update records");
          return RC::RECORD_DUPLICATE_KEY;
        }
      }
    }
  }

  // 执行更新
  for (size_t idx = 0; idx < records_.size(); idx++) {
    Record &old_record = records_[idx];
    Record &new_record = new_records[idx];

    // 调用事务接口执行更新
    rc = trx_->update_record(table_, old_record, new_record);
    
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to update record: %s", strrc(rc));
      return rc;
    }
  }
  
  return RC::SUCCESS;
}

