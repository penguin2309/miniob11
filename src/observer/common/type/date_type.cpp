#include "common/lang/comparator.h"
#include "common/log/log.h"
#include "common/type/date_type.h"
#include "common/value.h"
#include <iomanip>
#include <sstream>
int DateType::compare(const Value &left, const Value &right) const
{
  ASSERT(left.attr_type() == AttrType::DATES && right.attr_type() == AttrType::DATES, "invalid type");
  // date_type.cpp 第10行
  return common::compare_int(
      const_cast<void*>(static_cast<const void*>(&left.value_.int_value_)),
      const_cast<void*>(static_cast<const void*>(&right.value_.int_value_))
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