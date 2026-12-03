#pragma once
#include "Variable.h"
#include "Scan_Client.h"
#include "Robot_Server.h"

class c_Lczh_Remote : public c_Object
{
	Q_OBJECT
public:
	explicit c_Lczh_Remote(QObject *parent = nullptr);	// 构造函数
	~c_Lczh_Remote();									// 析构函数

public slots:
	void Init();											// 初始化：创建线程，绑定信号槽，启动线程
	void Scan_Remote_Connect(QString ip, quint16 port);		// 连接相机远程指令通道 (UDP)
	void Scan_Monitor_Connect(QString ip, quint16 port);		// 连接相机反馈通道 (UDP)
	void Scan_Tran_Connect(QString ip, quint16 port);		// 连接机械臂通信通道 (TCP)
	void Disconnect_Device();								// 断开所有设备连接
	void Start_Scan();										// 发送START命令至相机
	void Collector();										// 发送PHOTO命令至相机
	void Finish_Scan();										// 发送FINISH结束扫描
	void Send_Arm_Complete(QString fname);					// 2026-12-03 用户定稿：MySql 上传成功后才回机械臂 <COMPLETE><T1>!
	void Change_GAIN(QString gain);							// 修改相机增益值

signals:
	void Status(QString state);											// 状态日志
	void Set_Working();													// 所有通道连接完成
	void Set_Default();													// 通道断开恢复默认
	void Signal_Remote_Connect(QString ip, int port);					// 跨线程：连接远程指令通道
	void Signal_Remote_Write(QString ip, int port, QString value);		// 跨线程：写入远程指令
	void Signal_Remote_Disconnect();									// 跨线程：断开远程指令通道
	void Signal_Monitor_Connect(QString ip, int port);					// 跨线程：连接监控通道
	void Signal_Monitor_Disconnect();									// 跨线程：断开监控通道
	void Signal_Tran_Connect(QString ip, int port);						// 跨线程：连接传输通道
	void Signal_Tran_Disconnect();										// 跨线程：断开传输通道
	void Signal_Tran_Write(QString value);								// 跨线程：写入传输通道
	void Photo_Written(QString fname);									// 照片文件名已写入
	void Photo_Completed(QString fname);								// 照片采集已完成

private:
	c_Scan_Client m_Scan_Remote;      // 发送采集指令到相机 (UDP)
	c_Scan_Client m_Scan_Monitor;     // 接收相机反馈消息 (UDP)
	c_Robot_Server m_Scan_Tran;       // 接收机械臂消息 (TCP 服务端)

	QThread *m_Remote_Thread = nullptr;		// 远程指令通道线程
	QThread *m_Monitor_Thread = nullptr;	// 监控反馈通道线程
	QThread *m_Tran_Thread = nullptr;		// 机械臂传输通道线程

	QString m_CameraIP;			// 相机IP
	QString m_LastPart1;	// 2026-11-05 定稿：一级部件变化仅记录 Info 日志（FINISH 复位）；一级/二级部件/巡检点序号间无校验关系
	int m_LastCameraOk = -1;	// 2026-10-28 FFF：相机心跳状态去重（CAMERA&OK/ERROR 判定下移业务层，初始-1 确保首报）
	QString m_Camera_num = "T1";	// 相机编号
	QByteArray m_CGXi_Buffer;		// TCP 粘包接收缓冲区
	QString m_LastPhotoName;		// 最近一次发送的PHOTO文件名
	// 2026-10-28 用户定稿：PHOTO 超时重发——发送后 6s 未收到 PHOTO&COMPLETE 自动重发（3 次上限，超限报采集失败）
	QTimer *m_PhotoRetryTimer = nullptr;	// 重发定时器（singleShot 6s）
	int m_PhotoRetryCount = 0;				// 已重发次数（≤3）
	QString m_PhotoPendingFrame;			// 在途 PHOTO 帧（超时重发同帧，保证与机械臂当前轨迹一致）
	bool m_PhotoPending = false;			// PHOTO 在途标志
	// 2026-10-24 重构 T16：m_Collected 死字段已移除（只写不读，且断开回调误置位）

	private slots:
	void On_CGXi_Data(QByteArray data);				// CGXi TCP数据到达（粘包处理）
	void On_CGXi_Message(QByteArray buffer);		// CGXi完整消息处理
	void On_Camera_Feedback(QString msg);			// 相机反馈消息处理
	void On_Photo_Retry_Timeout();					// 2026-10-28 用户定稿：PHOTO 超时重发判定
	void Scan_Remote_Connect_Done();				// 远程指令通道连接完成
	void Scan_Remote_Disconnect_Done();				// 远程指令通道断开完成
	void Scan_Monitor_Connect_Done();				// 监控通道连接完成
	void Scan_Monitor_Disconnect_Done();			// 监控通道断开完成
	void Scan_Tran_Connect_Done();					// 传输通道连接完成
	void Scan_Tran_Disconnect_Done();				// 传输通道断开完成
	void Scan_Tran_Listen_Done();					// 传输通道监听完成

	QString Build_Photo_Filename();
	void Send_Photo_Now();	// 2026-10-27 现场：PHOTO 发送（自持锁快照+校验+发送），供非阻塞 50ms 延时路径调用
	void Send_To_Camera(const QString &payload);	// 2026-10-27 WW1：发送指令至采集软件（目标地址获取收敛，消除 8 处重复）
};
