
%{

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/log/log.h"
#include "common/lang/string.h"
#include "sql/parser/parse_defs.h"
#include "sql/parser/yacc_sql.hpp"
#include "sql/parser/lex_sql.h"
#include "sql/expr/expression.h"

using namespace std;

string token_name(const char *sql_string, YYLTYPE *llocp)
{
  return string(sql_string + llocp->first_column, llocp->last_column - llocp->first_column + 1);
}

int yyerror(YYLTYPE *llocp, const char *sql_string, ParsedSqlResult *sql_result, yyscan_t scanner, const char *msg)
{
  unique_ptr<ParsedSqlNode> error_sql_node = make_unique<ParsedSqlNode>(SCF_ERROR);
  error_sql_node->error.error_msg = msg;
  error_sql_node->error.line = llocp->first_line;
  error_sql_node->error.column = llocp->first_column;
  sql_result->add_sql_node(std::move(error_sql_node));
  return 0;
}

ArithmeticExpr *create_arithmetic_expression(ArithmeticExpr::Type type,
                                             Expression *left,
                                             Expression *right,
                                             const char *sql_string,
                                             YYLTYPE *llocp)
{
  ArithmeticExpr *expr = new ArithmeticExpr(type, left, right);
  expr->set_name(token_name(sql_string, llocp));
  return expr;
}

UnboundAggregateExpr *create_aggregate_expression(const char *aggregate_name,
                                           Expression *child,
                                           const char *sql_string,
                                           YYLTYPE *llocp)
{
  UnboundAggregateExpr *expr = new UnboundAggregateExpr(aggregate_name, child);
  expr->set_name(token_name(sql_string, llocp));
  return expr;
}

UnboundFunctionExpr *create_function_expression(const char *function_name,
                                                vector<unique_ptr<Expression>> &&args,
                                                const char *sql_string,
                                                YYLTYPE *llocp)
{
  UnboundFunctionExpr *expr = new UnboundFunctionExpr(function_name, std::move(args));
  expr->set_name(token_name(sql_string, llocp));
  return expr;
}

Expression *create_comparison_expression(CompOp comp, Expression *left, Expression *right, const char *sql_string, YYLTYPE *llocp)
{
  Expression *expr = new ComparisonExpr(comp, unique_ptr<Expression>(left), unique_ptr<Expression>(right));
  expr->set_name(token_name(sql_string, llocp));
  return expr;
}

Expression *merge_conjunction(Expression *left, Expression *right)
{
  if (left == nullptr) {
    return right;
  }
  if (right == nullptr) {
    return left;
  }
  vector<unique_ptr<Expression>> children;
  children.emplace_back(left);
  children.emplace_back(right);
  return new ConjunctionExpr(ConjunctionExpr::Type::AND, children);
}

ConditionSqlNode *try_build_simple_condition(Expression *left, Expression *right, CompOp comp)
{
  auto *condition = new ConditionSqlNode();
  condition->comp = comp;

  if (auto *left_field = dynamic_cast<UnboundFieldExpr *>(left)) {
    condition->left_is_attr = 1;
    condition->left_attr.relation_name = left_field->table_name();
    condition->left_attr.attribute_name = left_field->field_name();
  } else if (auto *left_value = dynamic_cast<ValueExpr *>(left)) {
    condition->left_is_attr = 0;
    condition->left_value = left_value->get_value();
  } else {
    delete condition;
    return nullptr;
  }

  if (auto *right_field = dynamic_cast<UnboundFieldExpr *>(right)) {
    condition->right_is_attr = 1;
    condition->right_attr.relation_name = right_field->table_name();
    condition->right_attr.attribute_name = right_field->field_name();
  } else if (auto *right_value = dynamic_cast<ValueExpr *>(right)) {
    condition->right_is_attr = 0;
    condition->right_value = right_value->get_value();
  } else {
    delete condition;
    return nullptr;
  }

  return condition;
}

%}

%define api.pure full
%define parse.error verbose
/** 启用位置标识 **/
%locations
%lex-param { yyscan_t scanner }
/** 这些定义了在yyparse函数中的参数 **/
%parse-param { const char * sql_string }
%parse-param { ParsedSqlResult * sql_result }
%parse-param { void * scanner }

//标识tokens
%token  SEMICOLON
        BY
        CREATE
        DROP
        INNER
        JOIN
        GROUP
        HAVING
        TABLE
        TABLES
        INDEX
        UNIQUE
        CALC
        SELECT
        DESC
        SHOW
        SYNC
        INSERT
        DELETE
        UPDATE
        LBRACE
        RBRACE
        COMMA
        TRX_BEGIN
        TRX_COMMIT
        TRX_ROLLBACK
        INT_T
        STRING_T
        FLOAT_T
        VECTOR_T
        DATE_T
        HELP
        EXIT
        DOT //QUOTE
        INTO
        VALUES
        FROM
        WHERE
        AND
        NOT
        SET
        ON
        LOAD
        DATA
        INFILE
        EXPLAIN
        STORAGE
        FORMAT
        AS
        PRIMARY
        KEY
        ANALYZE
        FIELDS
        TERMINATED
        ENCLOSED
        ROUND
        LENGTH
        DATE_FORMAT
        EQ
        LT
        GT
        LE
        GE
        NE
        NULL_T

/** union 中定义各种数据类型，真实生成的代码也是union类型，所以不能有非POD类型的数据 **/
%union {
  ParsedSqlNode *                            sql_node;
  ConditionExprSqlNode *                     condition;
  ConditionExprListSqlNode *                 condition_list;
  UpdateSqlNode *                            update_node;
  Value *                                    value;
  enum CompOp                                comp;
  std::vector<string>*                       string_list;  
  RelAttrSqlNode *                           rel_attr;
  vector<AttrInfoSqlNode> *                  attr_infos;
  AttrInfoSqlNode *                          attr_info;
  Expression *                               expression;
  vector<unique_ptr<Expression>> *           expression_list;
  vector<Value> *                            value_list;
  vector<RelAttrSqlNode> *                   rel_attr_list;
  vector<string> *                           key_list;
  FromSqlNode *                              from_node;
  char *                                     cstring;
  int                                        number;
  float                                      floats;
}

%destructor { delete $$; } <condition>
%destructor { delete $$; } <value>
%destructor { delete $$; } <rel_attr>
%destructor { delete $$; } <attr_infos>
%destructor { delete $$; } <expression>
%destructor { delete $$; } <expression_list>
%destructor { delete $$; } <value_list>
%destructor { delete $$; } <condition_list>
%destructor { delete $$; } <update_node>
// %destructor { delete $; } <rel_attr_list>
%destructor { delete $$; } <key_list>
%destructor { delete $$; } <from_node>

%token <number> NUMBER
%token <floats> FLOAT
%token <cstring> ID
%token <cstring> SSS
//非终结符

/** type 定义了各种解析后的结果输出的是什么类型。类型对应了 union 中的定义的成员变量名称 **/
%type <number>              type
%type <condition>           condition
%type <value>               value
%type <number>              number
%type <cstring>             relation
%type <comp>                comp_op
%type <rel_attr>            rel_attr
%type <attr_infos>          attr_def_list
%type <attr_info>           attr_def
%type <value_list>          value_list
%type <condition_list>      where
%type <condition_list>      condition_list
%type <number>              nullable_opt
%type <cstring>             storage_format
%type <cstring>             alias_opt
%type <key_list>            primary_key
%type <key_list>            attr_list
%type <from_node>           rel_list
%type <from_node>           table_ref
%type <expression>          expression
%type <expression>          aggregate_expression
%type <expression>          function_expression
%type <expression>          select_expression
%type <expression_list>     expression_list
%type <expression_list>     select_expression_list
%type <expression_list>     group_by
%type <expression> having
%type <cstring>             fields_terminated_by
%type <cstring>             enclosed_by
%type <sql_node>            calc_stmt
%type <sql_node>            select_stmt
%type <sql_node>            insert_stmt
%type <sql_node>            update_stmt
%type <update_node>         update_list
%type <sql_node>            delete_stmt
%type <sql_node>            create_table_stmt
%type <sql_node>            drop_table_stmt
%type <sql_node>            analyze_table_stmt
%type <sql_node>            show_tables_stmt
%type <sql_node>            desc_table_stmt
%type <sql_node>            create_index_stmt
%type <sql_node>            drop_index_stmt
%type <key_list>            attr_name_list
%type <sql_node>            sync_stmt
%type <sql_node>            begin_stmt
%type <sql_node>            commit_stmt
%type <sql_node>            rollback_stmt
%type <sql_node>            load_data_stmt
%type <sql_node>            explain_stmt
%type <sql_node>            set_variable_stmt
%type <sql_node>            help_stmt
%type <sql_node>            exit_stmt
%type <sql_node>            command_wrapper
// commands should be a list but I use a single command instead
%type <sql_node>            commands

%left '+' '-'
%left '*' '/'
%right UMINUS
%%

commands: command_wrapper opt_semicolon  //commands or sqls. parser starts here.
  {
    unique_ptr<ParsedSqlNode> sql_node = unique_ptr<ParsedSqlNode>($1);
    sql_result->add_sql_node(std::move(sql_node));
  }
  ;

command_wrapper:
    calc_stmt
  | select_stmt
  | insert_stmt
  | update_stmt
  | delete_stmt
  | create_table_stmt
  | drop_table_stmt
  | analyze_table_stmt
  | show_tables_stmt
  | desc_table_stmt
  | create_index_stmt
  | drop_index_stmt
  | sync_stmt
  | begin_stmt
  | commit_stmt
  | rollback_stmt
  | load_data_stmt
  | explain_stmt
  | set_variable_stmt
  | help_stmt
  | exit_stmt
    ;

exit_stmt:      
    EXIT {
      (void)yynerrs;  // 这么写为了消除yynerrs未使用的告警。如果你有更好的方法欢迎提PR
      $$ = new ParsedSqlNode(SCF_EXIT);
    };

help_stmt:
    HELP {
      $$ = new ParsedSqlNode(SCF_HELP);
    };

sync_stmt:
    SYNC {
      $$ = new ParsedSqlNode(SCF_SYNC);
    }
    ;

begin_stmt:
    TRX_BEGIN  {
      $$ = new ParsedSqlNode(SCF_BEGIN);
    }
    ;

commit_stmt:
    TRX_COMMIT {
      $$ = new ParsedSqlNode(SCF_COMMIT);
    }
    ;

rollback_stmt:
    TRX_ROLLBACK  {
      $$ = new ParsedSqlNode(SCF_ROLLBACK);
    }
    ;

drop_table_stmt:    /*drop table 语句的语法解析树*/
    DROP TABLE ID {
      $$ = new ParsedSqlNode(SCF_DROP_TABLE);
      $$->drop_table.relation_name = $3;
    };

analyze_table_stmt:  /* analyze table 语法的语法解析树*/
    ANALYZE TABLE ID {
      $$ = new ParsedSqlNode(SCF_ANALYZE_TABLE);
      $$->analyze_table.relation_name = $3;
    }
    ;

show_tables_stmt:
    SHOW TABLES {
      $$ = new ParsedSqlNode(SCF_SHOW_TABLES);
    }
    ;

desc_table_stmt:
    DESC ID  {
      $$ = new ParsedSqlNode(SCF_DESC_TABLE);
      $$->desc_table.relation_name = $2;
    }
    ;

create_index_stmt:    /*create index 语句的语法解析树*/
    CREATE INDEX ID ON ID LBRACE attr_name_list RBRACE
    {
      $$ = new ParsedSqlNode(SCF_CREATE_INDEX);
      CreateIndexSqlNode &create_index = $$->create_index;
      create_index.index_name = $3;
      create_index.relation_name = $5;
      create_index.attribute_names = *$7;
      create_index.is_unique=false;
      delete $7;
    }
    | CREATE UNIQUE INDEX ID ON ID LBRACE attr_name_list RBRACE
    {
      $$ = new ParsedSqlNode(SCF_CREATE_INDEX);
      CreateIndexSqlNode &create_index = $$->create_index;
      create_index.index_name = $4;
      create_index.relation_name = $6;
      create_index.attribute_names = *$8;
      create_index.is_unique = true;  
      delete $8;
    }
    ;

attr_name_list:
    ID
    {
      $$ = new std::vector<string>();
      $$->push_back($1);
    }
    | attr_name_list COMMA ID
    {
      $$ = $1;
      $$->push_back($3);
    }
    ;

drop_index_stmt:      /*drop index 语句的语法解析树*/
    DROP INDEX ID ON ID
    {
      $$ = new ParsedSqlNode(SCF_DROP_INDEX);
      $$->drop_index.index_name = $3;
      $$->drop_index.relation_name = $5;
    }
    ;
create_table_stmt:    /*create table 语句的语法解析树*/
    CREATE TABLE ID LBRACE attr_def_list primary_key RBRACE storage_format
    {
      $$ = new ParsedSqlNode(SCF_CREATE_TABLE);
      CreateTableSqlNode &create_table = $$->create_table;
      create_table.relation_name = $3;
      //free($3);

      create_table.attr_infos.swap(*$5);
      delete $5;

      if ($6 != nullptr) {
        create_table.primary_keys.swap(*$6);
        delete $6;
      }
      if ($8 != nullptr) {
        create_table.storage_format = $8;
      }
    }
    ;
    
attr_def_list:
    attr_def
    {
      $$ = new vector<AttrInfoSqlNode>;
      $$->emplace_back(*$1);
      delete $1;
    }
    | attr_def_list COMMA attr_def
    {
      $$ = $1;
      $$->emplace_back(*$3);
      delete $3;
    }
    ;
    
attr_def:
    ID type LBRACE number RBRACE nullable_opt
    {
      $$ = new AttrInfoSqlNode;
      $$->type = (AttrType)$2;
      $$->name = $1;
      $$->length = $4;
      $$->nullable = $6 != 0;
    }
    | ID type nullable_opt
    {
      $$ = new AttrInfoSqlNode;
      $$->type = (AttrType)$2;
      $$->name = $1;
      $$->length = 4;
      $$->nullable = $3 != 0;
    }
    ;
nullable_opt:
    /* empty */
    {
      $$ = 1;
    }
    | NULL_T
    {
      $$ = 1;
    }
    | NOT NULL_T
    {
      $$ = 0;
    }
    ;
number:
    NUMBER {$$ = $1;}
    ;
type:
    INT_T      { $$ = static_cast<int>(AttrType::INTS); }
    | STRING_T { $$ = static_cast<int>(AttrType::CHARS); }
    | FLOAT_T  { $$ = static_cast<int>(AttrType::FLOATS); }
    | VECTOR_T { $$ = static_cast<int>(AttrType::VECTORS); }
    | DATE_T   { $$ = static_cast<int>(AttrType::DATES); }
    ;
primary_key:
    /* empty */
    {
      $$ = nullptr;
    }
    | COMMA PRIMARY KEY LBRACE attr_list RBRACE
    {
      $$ = $5;
    }
    ;

attr_list:
    ID {
      $$ = new vector<string>();
      $$->push_back($1);
    }
    | ID COMMA attr_list {
      if ($3 != nullptr) {
        $$ = $3;
      } else {
        $$ = new vector<string>;
      }

      $$->insert($$->begin(), $1);
    }
    ;

insert_stmt:        /*insert   语句的语法解析树*/
    INSERT INTO ID VALUES LBRACE value_list RBRACE 
    {
      $$ = new ParsedSqlNode(SCF_INSERT);
      $$->insertion.relation_name = $3;
      $$->insertion.values.swap(*$6);
      delete $6;
    }
    ;

value_list:
    value
    {
      $$ = new vector<Value>;
      $$->emplace_back(*$1);
      delete $1;
    }
    | value_list COMMA value { 
      $$ = $1;
      $$->emplace_back(*$3);
      delete $3;
    }
    ;
value:
    NUMBER {
      $$ = new Value((int)$1);
      @$ = @1;
    }
    |FLOAT {
      $$ = new Value((float)$1);
      @$ = @1;
    }
    |SSS {
      char *tmp = common::substr($1,1,strlen($1)-2);
      $$ = new Value(tmp);
      free(tmp);
    }
    | NULL_T {
      Value *null_value = new Value();
      null_value->set_null();
      $$ = null_value;
    }
    ;
storage_format:
    /* empty */
    {
      $$ = nullptr;
    }
    | STORAGE FORMAT EQ ID
    {
      $$ = $4;
    }
    ;
    
delete_stmt:    /*  delete 语句的语法解析树*/
    DELETE FROM ID where 
    {
      $$ = new ParsedSqlNode(SCF_DELETE);
      $$->deletion.relation_name = $3;
      if ($4 != nullptr) {
        $$->deletion.conditions.swap($4->conditions);
        $$->deletion.condition_expression.reset($4->expression);
        delete $4;
      }
    }
    ;
update_stmt:      /*  update 语句的语法解析树*/
    UPDATE ID SET update_list where 
    {
      $$ = new ParsedSqlNode(SCF_UPDATE);
      $$->update.relation_name = $2;
      if ($4 != nullptr) {
        $$->update.attribute_names.swap($4->attribute_names);
        $$->update.values.swap($4->values);
        delete $4;
      }
      if ($5 != nullptr) {
        $$->update.conditions.swap($5->conditions);
        $$->update.condition_expression.reset($5->expression);
        delete $5;
      }
    }
    ;

update_list:
    ID EQ value
    {
      $$ = new UpdateSqlNode();
      $$->attribute_names.push_back($1);
      $$->values.push_back(*$3);
      delete $3;
    }
    | update_list COMMA ID EQ value
    {
      $$ = $1;
      $$->attribute_names.push_back($3);
      $$->values.push_back(*$5);
      delete $5;
    }
    ;
select_stmt:        /*  select 语句的语法解析树*/
    SELECT select_expression_list FROM rel_list where group_by having
    {
      $$ = new ParsedSqlNode(SCF_SELECT);
      if ($2 != nullptr) {
        $$->selection.expressions.swap(*$2);
        delete $2;
      }

      if ($4 != nullptr) {
        $$->selection.relations.swap($4->relations);
        $$->selection.relation_aliases.swap($4->relation_aliases);
        if (!$4->conditions.empty()) {
           $$->selection.conditions.insert($$->selection.conditions.end(), $4->conditions.begin(), $4->conditions.end());
        }
        if ($4->condition_expression) {
          $$->selection.condition_expression = std::move($4->condition_expression);
        }
        delete $4;
      }

      if ($5 != nullptr) {
        $$->selection.conditions.insert($$->selection.conditions.end(), $5->conditions.begin(), $5->conditions.end());
        $$->selection.condition_expression.reset(merge_conjunction($$->selection.condition_expression.release(), $5->expression));
        delete $5;
      }

      if ($6 != nullptr) {
        $$->selection.group_by.swap(*$6);
        delete $6;
      }
      if($7!=nullptr){
        $$->selection.having.reset($7);
      }
    }
    | SELECT select_expression_list where group_by having
    {
      $$ = new ParsedSqlNode(SCF_SELECT);
      if ($2 != nullptr) {
        $$->selection.expressions.swap(*$2);
        delete $2;
      }

      if ($3 != nullptr) {
        $$->selection.conditions.insert($$->selection.conditions.end(), $3->conditions.begin(), $3->conditions.end());
        $$->selection.condition_expression.reset(merge_conjunction($$->selection.condition_expression.release(), $3->expression));
        delete $3;
      }

      if ($4 != nullptr) {
        $$->selection.group_by.swap(*$4);
        delete $4;
      }
      if($5!=nullptr){
        $$->selection.having.reset($5);
      }
    }
    ;
calc_stmt:
    CALC expression_list
    {
      $$ = new ParsedSqlNode(SCF_CALC);
      $$->calc.expressions.swap(*$2);
      delete $2;
    }
    ;

select_expression_list:
    select_expression
    {
      $$ = new vector<unique_ptr<Expression>>;
      $$->emplace_back($1);
    }
    | select_expression COMMA select_expression_list
    {
      if ($3 != nullptr) {
        $$ = $3;
      } else {
        $$ = new vector<unique_ptr<Expression>>;
      }
      $$->emplace($$->begin(), $1);
    }
    ;
expression_list:
    expression
    {
      $$ = new vector<unique_ptr<Expression>>;
      $$->emplace_back($1);
    }
    | expression COMMA expression_list
    {
      if ($3 != nullptr) {
        $$ = $3;
      } else {
        $$ = new vector<unique_ptr<Expression>>;
      }
      $$->emplace($$->begin(), $1);
    }
    ;
select_expression:
    expression
    {
      $$ = $1;
    }
    | expression ID
    {
      $$ = $1;
      $$->set_name($2);
    }
    | expression AS ID
    {
      $$ = $1;
      $$->set_name($3);
    }
    ;
expression:
    expression '+' expression {
      $$ = create_arithmetic_expression(ArithmeticExpr::Type::ADD, $1, $3, sql_string, &@$);
    }
    | expression '-' expression {
      $$ = create_arithmetic_expression(ArithmeticExpr::Type::SUB, $1, $3, sql_string, &@$);
    }
    | expression '*' expression {
      $$ = create_arithmetic_expression(ArithmeticExpr::Type::MUL, $1, $3, sql_string, &@$);
    }
    | expression '/' expression {
      $$ = create_arithmetic_expression(ArithmeticExpr::Type::DIV, $1, $3, sql_string, &@$);
    }
    | LBRACE expression RBRACE {
      $$ = $2;
      $$->set_name(token_name(sql_string, &@$));
    }
    | '-' expression %prec UMINUS {
      $$ = create_arithmetic_expression(ArithmeticExpr::Type::NEGATIVE, $2, nullptr, sql_string, &@$);
    }
    | '*' {
      $$ = new StarExpr();
    }
    | value {
      $$ = new ValueExpr(*$1);
      $$->set_name(token_name(sql_string, &@$));
      delete $1;
    }
    | rel_attr {
      RelAttrSqlNode *node = $1;
      $$ = new UnboundFieldExpr(node->relation_name, node->attribute_name);
      $$->set_name(token_name(sql_string, &@$));
      delete $1;
    }
    | function_expression {
      $$ = $1;
    }
    | aggregate_expression {
      $$ = $1;
    }
    ;

function_expression:
    LENGTH LBRACE expression RBRACE {
      vector<unique_ptr<Expression>> args;
      args.emplace_back($3);
      $$ = create_function_expression("length", std::move(args), sql_string, &@$);
    }
    | ROUND LBRACE expression RBRACE {
      vector<unique_ptr<Expression>> args;
      args.emplace_back($3);
      $$ = create_function_expression("round", std::move(args), sql_string, &@$);
    }
    | ROUND LBRACE expression COMMA expression RBRACE {
      vector<unique_ptr<Expression>> args;
      args.emplace_back($3);
      args.emplace_back($5);
      $$ = create_function_expression("round", std::move(args), sql_string, &@$);
    }
    | DATE_FORMAT LBRACE expression COMMA expression RBRACE {
      vector<unique_ptr<Expression>> args;
      args.emplace_back($3);
      args.emplace_back($5);
      $$ = create_function_expression("date_format", std::move(args), sql_string, &@$);
    }
    ;

aggregate_expression:
    ID LBRACE expression RBRACE {
      $$ = create_aggregate_expression($1, $3, sql_string, &@$);
    }
    ;

rel_attr:
    ID {
      $$ = new RelAttrSqlNode;
      $$->attribute_name = $1;
    }
    | ID DOT ID {
      $$ = new RelAttrSqlNode;
      $$->relation_name  = $1;
      $$->attribute_name = $3;
    }
    ;

relation:
    ID {
      $$ = $1;
    }
    ;

alias_opt:
    /* empty */
    {
      $$ = nullptr;
    }
    | ID
    {
      $$ = $1;
    }
    | AS ID
    {
      $$ = $2;
    }
    ;

table_ref:
    relation alias_opt {
      $$ = new FromSqlNode();
      $$->relations.push_back($1);
      if ($2 == nullptr) {
        $$->relation_aliases.emplace_back();
      } else {
        $$->relation_aliases.push_back($2);
      }
    }
    | table_ref INNER JOIN relation alias_opt ON condition_list {
      $$ = $1;
      $$->relations.push_back($4);
      if ($5 == nullptr) {
        $$->relation_aliases.emplace_back();
      } else {
        $$->relation_aliases.push_back($5);
      }
      if ($7 != nullptr) {
        $$->conditions.insert($$->conditions.end(), $7->conditions.begin(), $7->conditions.end());
        $$->condition_expression.reset(merge_conjunction($$->condition_expression.release(), $7->expression));
        delete $7;
      }
    }
    ;

rel_list:
    table_ref {
      $$ = $1;
    }
    | rel_list COMMA table_ref {
      $$ = $1;
      $$->relations.insert($$->relations.end(), $3->relations.begin(), $3->relations.end());
      $$->relation_aliases.insert($$->relation_aliases.end(), $3->relation_aliases.begin(), $3->relation_aliases.end());
      $$->conditions.insert($$->conditions.end(), $3->conditions.begin(), $3->conditions.end());
      $$->condition_expression.reset(merge_conjunction($$->condition_expression.release(), $3->condition_expression.release()));
      delete $3;
    }
    ;

where:
    /* empty */
    {
      $$ = nullptr;
    }
    | WHERE condition_list {
      $$ = $2;  
    }
    ;
condition_list:
    /* empty */
    {
      $$ = nullptr;
    }
    | condition {
      $$ = new ConditionExprListSqlNode;
      if ($1->condition != nullptr) {
        $$->conditions.emplace_back(*$1->condition);
      }
      $$->expression = $1->expression;
      delete $1->condition;
      delete $1;
    }
    | condition AND condition_list {
      if ($3 != nullptr) {
        $$ = $3;
      } else {
        $$ = new ConditionExprListSqlNode;
      }
      if ($1->condition != nullptr) {
        $$->conditions.emplace_back(*$1->condition);
      }
      $$->expression = merge_conjunction($$->expression, $1->expression);
      delete $1->condition;
      delete $1;
    }
    ;
condition:
    expression comp_op expression
    {
      $$ = new ConditionExprSqlNode;
      $$->expression = create_comparison_expression($2, $1, $3, sql_string, &@$);
      $$->condition = try_build_simple_condition($1, $3, $2);
    }
    ;

comp_op:
      EQ { $$ = EQUAL_TO; }
    | LT { $$ = LESS_THAN; }
    | GT { $$ = GREAT_THAN; }
    | LE { $$ = LESS_EQUAL; }
    | GE { $$ = GREAT_EQUAL; }
    | NE { $$ = NOT_EQUAL; }
    ;

// your code here
group_by:
    /* empty */
    {
      $$ = nullptr;
    }
    | GROUP BY expression_list
    {
      // group by 的表达式范围与select查询值的表达式范围是不同的，比如group by不支持 *
      // 但是这里没有处理。
      $$ = $3;
    }
    ;
having:
    /* empty */
    {
      $$ = nullptr;
    }
    | HAVING expression
    {
      $$ = $2;
    }
    ;
load_data_stmt:
    LOAD DATA INFILE SSS INTO TABLE ID fields_terminated_by enclosed_by
    {
      char *tmp_file_name = common::substr($4, 1, strlen($4) - 2);
      
      $$ = new ParsedSqlNode(SCF_LOAD_DATA);
      $$->load_data.relation_name = $7;
      $$->load_data.file_name = tmp_file_name;
      if ($8 != nullptr) {
        char *tmp = common::substr($8,1,strlen($8)-2);
        $$->load_data.terminated = $8;
        free(tmp);
      }
      if ($9 != nullptr) {
        char *tmp = common::substr($9,1,strlen($9)-2);
        $$->load_data.enclosed = $9;
        free(tmp);
      }
      free(tmp_file_name);
    }
    ;

fields_terminated_by:
    /* empty */
    {
      $$ = nullptr;
    }
    | FIELDS TERMINATED BY SSS
    {
      $$ = $4;
    };

enclosed_by:
    /* empty */
    {
      $$ = nullptr;
    }
    | ENCLOSED BY SSS
    {
      $$ = $3;
    };

explain_stmt:
    EXPLAIN command_wrapper
    {
      $$ = new ParsedSqlNode(SCF_EXPLAIN);
      $$->explain.sql_node = unique_ptr<ParsedSqlNode>($2);
    }
    ;

set_variable_stmt:
    SET ID EQ value
    {
      $$ = new ParsedSqlNode(SCF_SET_VARIABLE);
      $$->set_variable.name  = $2;
      $$->set_variable.value = *$4;
      delete $4;
    }
    ;

opt_semicolon: /*empty*/
    | SEMICOLON
    ;
%%
//_____________________________________________________________________
extern void scan_string(const char *str, yyscan_t scanner);

int sql_parse(const char *s, ParsedSqlResult *sql_result) {
  yyscan_t scanner;
  std::vector<char *> allocated_strings;
  yylex_init_extra(static_cast<void*>(&allocated_strings),&scanner);
  scan_string(s, scanner);
  int result = yyparse(s, sql_result, scanner);

  for (char *ptr : allocated_strings) {
    free(ptr);
  }
  allocated_strings.clear();

  yylex_destroy(scanner);
  return result;
}
