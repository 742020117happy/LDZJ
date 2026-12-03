#pragma once
#include <QMutex>
#include "Variable.h"

class c_Sql_Remote : public c_Object
{
	Q_OBJECT
public:
	explicit c_Sql_Remote(QObject *parent = nullptr);	// 构造函数
	virtual ~c_Sql_Remote();							// 析构函数

signals:
	void Connect_Done();	// MySQL连接完成信号
	void Photo_Uploaded(QString fname);	// 2026-12-03：图像插库成功信号（驱动回机械臂 <COMPLETE><T1>!，先上传后应答定稿）

public slots:
	void init();						// 初始化MySQL
	void connect_mysql();				// 连接MySQL服务器
	void update_actual_return_time();		// 更新实际返回时间
	void On_Photo_Completed(QString fname);	// 照片采集完成回调

private:
	MYSQL *m_conn = nullptr;			// MySQL连接句柄
	QMutex *m_Mutex = nullptr;			// 互斥锁
	QList<QString> m_imagePathList;		// 待写入图片路径队列
	bool m_updatingReturnTime = false;	// 是否正在更新返回时间
	int m_flushRetryMs = 100;			// 2026-10-24 重构 T20：写库重试间隔（失败翻倍上限5s，成功复位）

	void flush_collect_time();		// 刷新采集时间（写入数据库）
	void flush_pending_images();		// 刷新待处理图片队列
};
