#include "offlinemessagemodel.hpp"
#include "db.h"
#include <string>
using namespace std;

// offlinemessage表: userid(int) message(varchar(1000))

void OfflineMsgModel::insert(int userid, string msg)
{
    MySQL mysql;
    if (!mysql.connect()) return;

    // 使用 mysql_real_escape_string 做专业 SQL 转义
    char sql[1024] = {0};
    snprintf(sql, sizeof(sql), "insert into offlinemessage(userid, message) values(%d, '%s')",
            userid, mysql.escape(msg).c_str());

    mysql.update(sql);
}

void OfflineMsgModel::remove(int userid)
{
    char sql[1024] = {0};
    snprintf(sql, sizeof(sql), "delete from offlinemessage where userid = %d", userid);

    MySQL mysql;
    if (mysql.connect())
    {
        mysql.update(sql);
    }
}

vector<string> OfflineMsgModel::query(int userid)
{
    char sql[1024] = {0};
    snprintf(sql, sizeof(sql), "select message from offlinemessage where userid = %d", userid);

    vector<string> vec;
    MySQL mysql;
    if (mysql.connect())
    {
        MYSQL_RES *res = mysql.query(sql);
        if (res != nullptr)
        {
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                vec.push_back(row[0]);
            }
            mysql_free_result(res);
        }
    }
    return vec;
}
