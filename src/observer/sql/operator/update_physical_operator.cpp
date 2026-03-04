#include "sql/operator/update_physical_operator.h"
#include "sql/stmt/update_stmt.h"
#include "storage/table/table.h"
#include "storage/trx/trx.h"
#include "common/log/log.h"
#include <cstring>
using namespace std;



RC UpdatePhysicalOperator::next() { return RC::RECORD_EOF; }

RC UpdatePhysicalOperator::close() { return RC::SUCCESS; }

UpdatePhysicalOperator::UpdatePhysicalOperator(Table *table, const FieldMeta *field_meta, const Value &value)
    : table_(table), field_meta_(field_meta), value_(value)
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

    // 遍历收集到的旧记录
  for (Record &old_record : records_) {
    // 1. 创建新记录，并复制旧记录的内容
    Record new_record;
    new_record.set_rid(old_record.rid());
    new_record.set_key(old_record.key());
    rc = new_record.new_record(old_record.len());
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to allocate memory for new record. rc=%s", strrc(rc));
      return rc;
    }
    memcpy(new_record.data(), old_record.data(), old_record.len());
    
    // 2. 修改指定字段的值
    // field_meta_->offset() 是字段在记录中的字节偏移量
    // field_meta_->len() 是字段长度
    // value_.data 是新值的指针
    
    // 获取新记录的数据缓冲区指针
    char *record_data = new_record.data(); 
    
    // 定位到要修改的字段位置
    char *field_ptr = record_data + field_meta_->offset();
    
    // 执行内存拷贝，把新值写入该位置
    if (field_meta_->type() == AttrType::CHARS) {
      // 对于字符串类型，需要安全拷贝，防止越界读取
      // Value中的字符串长度可能小于字段定义的长度
      const char *src_data = value_.data();
      int src_len = value_.length();
      int dest_len = field_meta_->len();
      
      int copy_len = (src_len < dest_len) ? src_len : dest_len;
      
      // 拷贝有效数据
      memcpy(field_ptr, src_data, copy_len);
      
      // 如果源数据较短，剩余部分填充0
      if (copy_len < dest_len) {
        memset(field_ptr + copy_len, 0, dest_len - copy_len);
      }
    } 
    else if (field_meta_->type() == AttrType::DATES) {
      if (value_.attr_type() == AttrType::CHARS) {
        Value date_value;
        RC rc = Value::cast_to(value_, AttrType::DATES, date_value);
        if (rc != RC::SUCCESS) {
          LOG_WARN("failed to cast string to date. rc=%s", strrc(rc));
          return rc;
        }
        memcpy(field_ptr, date_value.data(), field_meta_->len());
      } 
      else {
        memcpy(field_ptr, value_.data(), field_meta_->len());
      }
    } 
    else {
      // 对于其他定长类型(int/float等)，直接拷贝
      // 注意：这里假设 value_ 的类型与 field_meta_ 类型一致且长度匹配
      // 如果类型不匹配(如 string赋值给int)，这里简单的memcpy可能会导致数据错误
      // 但为了修复 crash 问题，我们首先保证内存访问安全
      memcpy(field_ptr, value_.data(), field_meta_->len());
    }

    // 3. 调用事务接口执行更新
    // 必须传入 old_record 和 new_record，因为MVCC或UndoLog需要旧值
    rc = trx_->update_record(table_, old_record, new_record);
    
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to update record: %s", strrc(rc));
      return rc;
    }
  }
  
  return RC::SUCCESS;
}

