#include "common/lang/comparator.h"
#include "common/log/log.h"
#include "common/type/date_type.h"
#include "common/value.h"
#include <iomanip>
#include <sstream>
int DateType::compare(const Value &left, const Value &right) const
{
  // 获取要比较的两个值
  Value left_val = left;
  Value right_val = right;
  
  // 如果左边是字符串，尝试转换为日期
  if (left.attr_type() == AttrType::CHARS) {
    const char *str = left.get_string().c_str();
    int y, m, d;
    if (sscanf(str, "%d-%d-%d", &y, &m, &d) == 3) {
      if (is_valid_date(y, m, d)) {
        // 转换为日期
        left_val.set_date(y, m, d);
      } else {
        // 无效日期，当作最小值处理
        left_val.set_date(0, 1, 1);
        LOG_WARN("invalid date string: %s", str);
      }
    } else {
      // 无法解析，当作最小值处理
      left_val.set_date(0, 1, 1);
      LOG_WARN("cannot parse date from string: %s", str);
    }
  }
  
  // 如果右边是字符串，同样处理
  if (right.attr_type() == AttrType::CHARS) {
    const char *str = right.get_string().c_str();
    int y, m, d;
    if (sscanf(str, "%d-%d-%d", &y, &m, &d) == 3) {
      if (is_valid_date(y, m, d)) {
        right_val.set_date(y, m, d);
      } else {
        right_val.set_date(0, 1, 1);
        LOG_WARN("invalid date string: %s", str);
      }
    } else {
      right_val.set_date(0, 1, 1);
      LOG_WARN("cannot parse date from string: %s", str);
    }
  }
  
  // 确保两边都是日期类型
  ASSERT(left_val.attr_type() == AttrType::DATES && 
         right_val.attr_type() == AttrType::DATES, 
         "after conversion, left type=%d, right type=%d", 
         left_val.attr_type(), right_val.attr_type());
  
  // 比较日期
  return common::compare_int(
      const_cast<void*>(static_cast<const void*>(&left_val.value_.int_value_)),
      const_cast<void*>(static_cast<const void*>(&right_val.value_.int_value_))
  );
}

RC DateType::set_value_from_str(Value &val, const string &data) const
{
  int year, month, day;
  if(sscanf(data.c_str(), "%d-%d-%d", &year, &month, &day) != 3) {
    return RC::INVALID_ARGUMENT;
  }
  if (!is_valid_date(year, month, day)) {
    return RC::INVALID_ARGUMENT;
  }
  val.set_date(year, month, day);
  return RC::SUCCESS;
}

RC DateType::cast_to(const Value &val, AttrType type, Value &result) const
{
  switch (type) {
    default: return RC::UNIMPLEMENTED;
  }
  return RC::SUCCESS;
}

int DateType::cast_cost(AttrType type)
{
  if (type == AttrType::DATES) {
    return 0;
  }
  return INT32_MAX;
}

RC DateType::to_string(const Value &val, string &result) const
{
  stringstream ss;
  int year = val.value_.int_value_ / 10000;
  int month = (val.value_.int_value_ / 100) % 100;
  int day = val.value_.int_value_ % 100;
  ss << year << "-" << std::setfill('0') << std::setw(2) << month << "-" << std::setw(2) << day; 
  result = ss.str();
  return RC::SUCCESS;
}

bool DateType::is_valid_date(int year, int month, int day) {
    // 范围检查
    if (year < 0 || year > 9999) return false;
    if (month < 1 || month > 12) return false;
    if (day < 1 || day > 31) return false;
    
    // 每月天数
    int days_in_month[] = {31, 28, 31, 30, 31, 30, 
                           31, 31, 30, 31, 30, 31};
    
    // 闰年判断
    bool is_leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    if (is_leap) {
        days_in_month[1] = 29;
    }
    
    // 检查日期是否有效
    return day <= days_in_month[month - 1];
}