#pragma execution_character_set("utf-8")
#include "Lczh_Remote.h"
#include <QRegExp>	// 2026-10-27 现场：START 帧 remove 空白防御

/*************************************************************************************************************************************************
**Function:构造函数
*************************************************************************************************************************************************/
c_Lczh_Remote::c_Lczh_Remote(QObject *parent) : c_Object(parent)
{
}

/*************************************************************************************************************************************************
**Function:析构函数 - 断开所有设备连接并等待线程退出
*************************************************************************************************************************************************/
c_Lczh_Remote::~c_Lczh_Remote()
{
	emit Status("采集机：父类正常析构");
	Disconnect_Device();
	if (m_Remote_Thread->isRunning()) {
		m_Remote_Thread->requestInterruption();
		m_Remote_Thread->quit();
		m_Remote_Thread->wait();
	}
	if (m_Monitor_Thread->isRunning()){
		m_Monitor_Thread->requestInterruption();
		m_Monitor_Thread->quit();
		m_Monitor_Thread->wait();
	}
	if (m_Tran_Thread->isRunning()) {
		m_Tran_Thread->requestInterruption();
		m_Tran_Thread->quit();
		m_Tran_Thread->wait();
	}
}

/*************************************************************************************************************************************************
**Function:初始化 - 创建三个线程(UDP指令/监控/TCP传输)，绑定跨线程信号槽，启动线程
*************************************************************************************************************************************************/
void c_Lczh_Remote::Init()
{
	// 2026-10-24 重构 T25：重入保护
	if (m_Remote_Thread || m_Monitor_Thread || m_Tran_Thread) { emit Status("精扫相机：Init 已执行，跳过重复初始化"); return; }
	m_Remote_Thread = new QThread(this);
	m_Monitor_Thread = new QThread(this);
	m_Tran_Thread = new QThread(this);

	m_Scan_Remote.moveToThread(m_Remote_Thread);
	m_Scan_Monitor.moveToThread(m_Monitor_Thread);
	m_Scan_Tran.moveToThread(m_Tran_Thread);

	QObject::connect(m_Remote_Thread, &QThread::started, &m_Scan_Remote, &c_Scan_Client::Init);
	QObject::connect(m_Monitor_Thread, &QThread::started, &m_Scan_Monitor, &c_Scan_Client::Init);
	QObject::connect(m_Tran_Thread, &QThread::started, &m_Scan_Tran, &c_Robot_Server::Init);

	QObject::connect(m_Remote_Thread, &QThread::finished, &m_Scan_Remote, &c_Scan_Client::deleteLater);
	QObject::connect(m_Monitor_Thread, &QThread::finished, &m_Scan_Monitor, &c_Scan_Client::deleteLater);
	QObject::connect(m_Tran_Thread, &QThread::finished, &m_Scan_Tran, &c_Robot_Server::deleteLater);

	// ====== 跨线程信号槽绑定 ======
	QObject::connect(this, &c_Lczh_Remote::Signal_Remote_Connect, &m_Scan_Remote, &c_Scan_Client::Connect_Device);
	QObject::connect(this, &c_Lczh_Remote::Signal_Remote_Write, &m_Scan_Remote, &c_Scan_Client::Write_String);
	QObject::connect(this, &c_Lczh_Remote::Signal_Remote_Disconnect, &m_Scan_Remote, &c_Scan_Client::Disconnect_Device);
	QObject::connect(this, &c_Lczh_Remote::Signal_Monitor_Connect, &m_Scan_Monitor, &c_Scan_Client::Connect_Device);
	QObject::connect(this, &c_Lczh_Remote::Signal_Monitor_Disconnect, &m_Scan_Monitor, &c_Scan_Client::Disconnect_Device);
	QObject::connect(this, &c_Lczh_Remote::Signal_Tran_Connect, &m_Scan_Tran, &c_Robot_Server::Connect_Device);
	QObject::connect(this, &c_Lczh_Remote::Signal_Tran_Disconnect, &m_Scan_Tran, &c_Robot_Server::Disconnect_Device);
	QObject::connect(this, &c_Lczh_Remote::Signal_Tran_Write, &m_Scan_Tran, &c_Robot_Server::Write_String);

	// 2026-10-28 用户定稿：PHOTO 超时重发定时器（6s singleShot）
	m_PhotoRetryTimer = new QTimer(this);
	m_PhotoRetryTimer->setSingleShot(true);
	QObject::connect(m_PhotoRetryTimer, &QTimer::timeout, this, &c_Lczh_Remote::On_Photo_Retry_Timeout);

	QObject::connect(&m_Scan_Tran, &c_Robot_Server::Read_Done, this, &c_Lczh_Remote::On_CGXi_Data);
	QObject::connect(&m_Scan_Monitor, &c_Scan_Client::Read_String_Done, this, &c_Lczh_Remote::On_Camera_Feedback);
	// 2026-10-28 FFF：Camera_Status 桥接移除——CAMERA 心跳判定与去重下移至 On_Camera_Feedback（通讯层只透传）
	// 2026-10-26 现场：Scan_Client 文本状态桥接至模块日志（IP/端口显示于左精扫消息.log）
	QObject::connect(&m_Scan_Remote, &c_Scan_Client::Status_Text, this, [this](QString msg) { emit Status(msg); });
	QObject::connect(&m_Scan_Monitor, &c_Scan_Client::Status_Text, this, [this](QString msg) { emit Status(msg); });
	QObject::connect(&m_Scan_Remote, &c_Scan_Client::Connect_Done, this, &c_Lczh_Remote::Scan_Remote_Connect_Done);
	QObject::connect(&m_Scan_Remote, &c_Scan_Client::Disconnect_Done, this, &c_Lczh_Remote::Scan_Remote_Disconnect_Done);
	QObject::connect(&m_Scan_Monitor, &c_Scan_Client::Connect_Done, this, &c_Lczh_Remote::Scan_Monitor_Connect_Done);
	QObject::connect(&m_Scan_Monitor, &c_Scan_Client::Disconnect_Done, this, &c_Lczh_Remote::Scan_Monitor_Disconnect_Done);
	QObject::connect(&m_Scan_Tran, &c_Robot_Server::Connect_Done, this, &c_Lczh_Remote::Scan_Tran_Connect_Done);
	QObject::connect(&m_Scan_Tran, &c_Robot_Server::Disconnect_Done, this, &c_Lczh_Remote::Scan_Tran_Disconnect_Done);
	QObject::connect(&m_Scan_Tran, &c_Robot_Server::Listen_Done, this, &c_Lczh_Remote::Scan_Tran_Listen_Done);

	// ====== 状态日志 ======
	QObject::connect(&m_Scan_Tran, QOverload<int>::of(&c_Robot_Server::Status), this, [=](int state) { emit Status(m_Camera_num + "相机指令：" + TCP_Status(state)); });
	QObject::connect(&m_Scan_Remote, QOverload<int>::of(&c_Scan_Client::Status), this, [=](int state) { emit Status(m_Camera_num + "相机采集：" + TCP_Status(state)); });
	QObject::connect(&m_Scan_Monitor, QOverload<int>::of(&c_Scan_Client::Status), this, [=](int state) { emit Status(m_Camera_num + "相机反馈：" + TCP_Status(state)); });

	m_Remote_Thread->start();
	m_Monitor_Thread->start();
	m_Tran_Thread->start();
}

/*************************************************************************************************************************************************
**Function:连接相机远程指令通道 (UDP)
*************************************************************************************************************************************************/
void c_Lczh_Remote::Scan_Remote_Connect(QString ip, quint16 port)
{
	// 2026-10-25 L：相机连接请求（只记录，不改变三通道连接流程）
	c_Log::Info("SCAN", "Connect", QString("request ip=%1 port=%2").arg(ip).arg(port));
	// 2026-10-26 现场定稿：发送通道恢复绑定 8001（6.35:8001 → 6.34:8001 采集指令）；
	// 与采集软件 0.0.0.0:8001 的冲突由现场将采集软件绑定地址改为 192.168.6.34 解决
	emit Signal_Remote_Connect(ip, port);
}

/*************************************************************************************************************************************************
**Function:连接相机监控反馈通道 (UDP)
*************************************************************************************************************************************************/
void c_Lczh_Remote::Scan_Monitor_Connect(QString ip, quint16 port)
{
	emit Signal_Monitor_Connect(ip, port);
}

/*************************************************************************************************************************************************
**Function:连接机械臂通信通道 (TCP)
*************************************************************************************************************************************************/
void c_Lczh_Remote::Scan_Tran_Connect(QString ip, quint16 port)
{
	// 2026-10-26 现场定稿：机械臂消息转发 Socket 监听 192.168.6.35:9000（CGXi TCP 转发通道）
	c_Log::Info("SCAN", "Tran", QString("listen 192.168.6.35:%1").arg(port));
	emit Signal_Tran_Connect(ip, port);
}

/*************************************************************************************************************************************************
**Function:开始扫描 - 发送START命令至相机
*************************************************************************************************************************************************/
void c_Lczh_Remote::Start_Scan()
{
	{	// 2026-10-24 T86：workState 跨线程读（Server/GUI），写侧持写锁
		QWriteLocker locker(&c_Variable::g_lock);
		c_Variable::getInstance().g_Work_DB.workState = 2;	// 2026-10-24 CC：直接访问
	}
	// 2026-10-24 T97：g_Work_DB 字段跨线程写，读侧持读锁快照后拼命令
	QString cmd;
	QString carType;
	QString wheelsetKind;
	{
		QReadLocker locker(&c_Variable::g_lock);
		carType = c_Variable::getInstance().g_Work_DB.carType;
		wheelsetKind = c_Variable::getInstance().g_Work_DB.wheelsetKind;
	}
	// 2026-10-27 现场：车型/轮对类型空值防御（协议 START 第5段，空值发畸形帧污染采集软件）
	if (carType.isEmpty() || wheelsetKind.isEmpty()) {
		c_Log::Warn("SCAN", "Cmd", "START rejected: carType/wheelsetKind empty（请先下发巡检任务）");
		return;
	}
	{
		QReadLocker locker(&c_Variable::g_lock);
		// 2026-11-06 用户定稿：弃用 startTime——taskId={yyyyMMddHHmm}{wheelsetNo}{carType}，
		// 用 taskId 前 12 位（前 8 位 yyyyMMdd + 中 4 位 HHmm）代替 startTime 在采集指令中的作用
		// 协议帧：START&{sendUnit}&{yyyyMMdd}&{HHmm}&{carType}{wheelsetKind}&{taskId}
		QString taskIdSnap = c_Variable::getInstance().g_Work_DB.taskId;
		cmd = QString("START&%1&%2&%3&%4%5&%6")
			.arg(c_Variable::getInstance().g_Work_DB.sendUnit)
			.arg(taskIdSnap.left(8))
			.arg(taskIdSnap.mid(8, 4))
			.arg(carType)
			.arg(wheelsetKind)
			.arg(taskIdSnap);
	}
	// 2026-10-25 L：START 指令发送（只打印允许字段：任务ID/轮对号/车轴号，不打印完整命令串）
	c_Log::Info("SCAN", "Cmd", QString("send START task_id=%1 wheel=%2 axle=%3")
		.arg(c_Variable::getInstance().g_Work_DB.taskId)
		.arg(c_Variable::getInstance().g_Work_DB.wheelsetNo)
		.arg(c_Variable::getInstance().g_Work_DB.axleNo));
	Send_To_Camera(cmd.remove(QRegExp("\\s")));	// 2026-10-27 用户定稿：所有指令均无空格；WW1 目标地址收敛
}

/*************************************************************************************************************************************************
**Function:采集 - 发送PHOTO命令至相机
*************************************************************************************************************************************************/
void c_Lczh_Remote::Collector()
{
	m_LastPhotoName = Build_Photo_Filename();
	// 2026-10-24 T97：读侧快照；2026-10-26 协议：PHOTO&{carType}{wheelsetKind}&{原始图像名称}
	QString cmd;
	QString carType;
	QString wheelsetKind;
	{
		QReadLocker locker(&c_Variable::g_lock);
		carType = c_Variable::getInstance().g_Work_DB.carType;
		wheelsetKind = c_Variable::getInstance().g_Work_DB.wheelsetKind;
	}
	// 2026-10-27 现场：车型/轮对类型空值防御（协议 PHOTO 第2段，空值会发畸形帧污染采集软件）
	if (carType.isEmpty() || wheelsetKind.isEmpty()) {
		c_Log::Warn("SCAN", "Cmd", "PHOTO rejected: carType/wheelsetKind empty");
		return;
	}
	{
		QReadLocker locker(&c_Variable::g_lock);
		cmd = QString("PHOTO&%1%2&%3")
			.arg(carType)
			.arg(wheelsetKind)
			.arg(m_LastPhotoName);
	}
	Send_To_Camera(cmd.remove(QRegExp("\\s")));	// 2026-10-27 用户定稿：所有指令均无空格；WW1 目标地址收敛
	// 2026-10-28 用户定稿：PHOTO 超时重发（手动拍照同样 6s/3 次重发机制）
	m_PhotoPendingFrame = cmd.remove(QRegExp("\\s"));
	m_PhotoRetryCount = 0;
	m_PhotoPending = true;
	if (m_PhotoRetryTimer) { m_PhotoRetryTimer->start(6000); }
	// 2026-10-25 L：PHOTO 指令发送（照片文件名允许打印）
	c_Log::Info("SCAN", "Cmd", QString("send PHOTO name=%1").arg(m_LastPhotoName));
	emit Photo_Written(m_LastPhotoName);
}

/*************************************************************************************************************************************************
**Function:结束扫描 - 发送FINISH命令至相机
*************************************************************************************************************************************************/
void c_Lczh_Remote::Finish_Scan()
{
	Send_To_Camera("PHOTO&FINISH");	// WW1 目标地址收敛（固定帧无空格）
	{	// 2026-10-24 T86：workState 跨线程读，写侧持写锁
		QWriteLocker locker(&c_Variable::g_lock);
		c_Variable::getInstance().g_Work_DB.workState = 4;
	}
}

/*************************************************************************************************************************************************
**Function:修改相机增益值（校验 0-100 范围）
*************************************************************************************************************************************************/
void c_Lczh_Remote::Change_GAIN(QString gain)
{
	bool ok = false;
	int val = gain.toInt(&ok);
	if (!ok || val < 0 || val > 100) {
		emit Status(m_Camera_num + "增益值无效：" + gain);
		return;
	}
	{	// 2026-10-24 T86：currentGain 跨线程读，写侧持写锁
		QWriteLocker locker(&c_Variable::g_lock);
		c_Variable::getInstance().g_Work_DB.currentGain = val;
	}
	Send_To_Camera(QString("CHANGE&GAIN&%1&T1").arg(val).remove(QRegExp("\\s")));	// 2026-10-27 用户定稿：所有指令均无空格；WW1 目标地址收敛；2026-12-01 用户定稿：指令尾部追加 &T1
}

/*************************************************************************************************************************************************
**Function:远程指令通道连接完成回调
*************************************************************************************************************************************************/
void c_Lczh_Remote::Scan_Remote_Connect_Done()
{
	c_Variable::getInstance().g_Prec_Scan_120.Remote_Connected = true;
	// 2026-10-25 L：相机连接成功（只记录，不改变 Set_Working 联动）
	c_Log::Info("SCAN", "Connect", "success");
	if (c_Variable::getInstance().g_Prec_Scan_120.Monitor_Connected && c_Variable::getInstance().g_Prec_Scan_120.Tran_Listen) {
		emit Set_Working();
	}
}

/*************************************************************************************************************************************************
**Function:远程指令通道断开完成回调
*************************************************************************************************************************************************/
void c_Lczh_Remote::Scan_Remote_Disconnect_Done()
{
	c_Variable::getInstance().g_Prec_Scan_120.Remote_Connected = false;
	// 2026-10-25 L：相机断开（只记录，不改变 Set_Default 联动）
	c_Log::Warn("SCAN", "Disconnect", "state=disconnected");
	emit Set_Default();
}

/*************************************************************************************************************************************************
**Function:监控通道连接完成回调
*************************************************************************************************************************************************/
void c_Lczh_Remote::Scan_Monitor_Connect_Done()
{
	c_Variable::getInstance().g_Prec_Scan_120.Monitor_Connected = true;
	if (c_Variable::getInstance().g_Prec_Scan_120.Remote_Connected && c_Variable::getInstance().g_Prec_Scan_120.Tran_Connected) {
		emit Set_Working();
	}
}

/*************************************************************************************************************************************************
**Function:监控通道断开完成回调
*************************************************************************************************************************************************/
void c_Lczh_Remote::Scan_Monitor_Disconnect_Done()
{
	c_Variable::getInstance().g_Prec_Scan_120.Monitor_Connected = false;
	emit Set_Default();
}

/*************************************************************************************************************************************************
**Function:传输通道连接完成回调
*************************************************************************************************************************************************/
void c_Lczh_Remote::Scan_Tran_Connect_Done()
{
	c_Variable::getInstance().g_Prec_Scan_120.Tran_Connected = true;
	c_Variable::getInstance().g_Prec_Scan_120.num++;
	if (c_Variable::getInstance().g_Prec_Scan_120.Remote_Connected && c_Variable::getInstance().g_Prec_Scan_120.Monitor_Connected) {
		emit Set_Working();
	}
}

/*************************************************************************************************************************************************
**Function:传输通道断开完成回调
*************************************************************************************************************************************************/
void c_Lczh_Remote::Scan_Tran_Disconnect_Done()
{
	c_Variable::getInstance().g_Prec_Scan_120.Tran_Connected = false;
	c_Variable::getInstance().g_Prec_Scan_120.num = 0;
	emit Set_Default();
}

/*************************************************************************************************************************************************
**Function:传输通道监听完成回调
*************************************************************************************************************************************************/
void c_Lczh_Remote::Scan_Tran_Listen_Done()
{
	c_Variable::getInstance().g_Prec_Scan_120.Tran_Listen = true;
	// 2026-10-25 L：转发监听状态（只记录，不改变监听逻辑）
	c_Log::Info("SCAN", "Listen", "state=true");
}

/*************************************************************************************************************************************************
**Function:构建照片文件名（根据任务参数拼接）
*************************************************************************************************************************************************/
QString c_Lczh_Remote::Build_Photo_Filename()
{
	// 2026-10-24 T97：g_Work_DB 字段跨线程读，读侧持锁字段快照后拼命令
	// 2026-10-26 协议定稿（质检机器人图像采集协议.docx）：
	// 原始图像名称 = T1-{yyyyMMdd}-{carType}{wheelsetKind}-{axleType}{wheelsetNo}-{axleNo}-{posId}-{currentProg}-{currentPart1}-{currentPart2}-{currentPointStr}
	// 示例：T1-20261024-CRH380BM3B-22079109M3B22079-ZQM3B2207901-2-33-ZDZZ-05-01
	//（N- 前缀与 .tiff/.jpg/.xyz/.png 后缀由采集软件生成）
	QString name;
	{
		QReadLocker locker(&c_Variable::g_lock);
		// 2026-11-06 用户定稿：弃用 startTime——文件名 yyyyMMdd 段改用 taskId 前 8 位
		//（taskId={yyyyMMddHHmm}{wheelsetNo}{carType}）
		QString taskIdSnap = c_Variable::getInstance().g_Work_DB.taskId;
		name = QString("T1-%1-%2%3-%4%5-%6-%7-%8-%9-%10-%11")
			.arg(taskIdSnap.left(8))
			.arg(c_Variable::getInstance().g_Work_DB.carType)
			.arg(c_Variable::getInstance().g_Work_DB.wheelsetKind)
			.arg(c_Variable::getInstance().g_Work_DB.axleType)
			.arg(c_Variable::getInstance().g_Work_DB.wheelsetNo)
			.arg(c_Variable::getInstance().g_Work_DB.axleNo)
			.arg(c_Variable::getInstance().g_Work_DB.posId)
			.arg(c_Variable::getInstance().g_Work_DB.currentProg)
			.arg(c_Variable::getInstance().g_Work_DB.currentPart1)
			.arg(c_Variable::getInstance().g_Work_DB.currentPart2)
			.arg(c_Variable::getInstance().g_Work_DB.currentPointStr);
	}
	return name;
}

/*************************************************************************************************************************************************
/*************************************************************************************************************************************************
**Function:PHOTO 发送（2026-10-27 现场：自持锁快照+校验+发送，供非阻塞 50ms 延时路径调用）
*************************************************************************************************************************************************/
void c_Lczh_Remote::Send_Photo_Now()
{
	QString carType, wheelsetKind, repairLevel, sendUnit, wheelsetNo, axleNo;
	{
		QReadLocker locker(&c_Variable::g_lock);
		carType      = c_Variable::getInstance().g_Work_DB.carType;
		wheelsetKind = c_Variable::getInstance().g_Work_DB.wheelsetKind;
		repairLevel  = c_Variable::getInstance().g_Work_DB.repairLevel;
		sendUnit     = c_Variable::getInstance().g_Work_DB.sendUnit;
		wheelsetNo   = c_Variable::getInstance().g_Work_DB.wheelsetNo;
		axleNo       = c_Variable::getInstance().g_Work_DB.axleNo;
	}
	// 2026-11-06 定稿：startTime 弃用（文件名时间取自 taskId）——校验移除 startTime
	if (repairLevel.isEmpty() || sendUnit.isEmpty() ||
		wheelsetNo.isEmpty() || axleNo.isEmpty() || carType.isEmpty() || wheelsetKind.isEmpty()) {
		emit Status(m_Camera_num + "CGXi消息：PHOTO指令缺少WEB任务参数");
		return;
	}
	m_LastPhotoName = Build_Photo_Filename();
	// 2026-10-26 协议定稿：PHOTO&{carType}{wheelsetKind}&{原始图像名称}；2026-10-27 用户定稿：所有指令均无空格
	QString frame = QString("PHOTO&%1%2&%3").arg(carType, wheelsetKind, m_LastPhotoName).remove(QRegExp("\\s"));
	Send_To_Camera(frame);
	// 2026-10-28 用户定稿：PHOTO 超时重发——6 秒未收到 PHOTO&COMPLETE 自动重发（3 次上限，超限报采集失败）
	m_PhotoPendingFrame = frame;
	m_PhotoRetryCount = 0;
	m_PhotoPending = true;
	if (m_PhotoRetryTimer) { m_PhotoRetryTimer->start(6000); }
	emit Photo_Written(m_LastPhotoName);
}

/*************************************************************************************************************************************************
**Function:发送指令至采集软件（2026-10-27 WW1：目标地址获取收敛，消除 8 处重复）
*************************************************************************************************************************************************/
void c_Lczh_Remote::Send_To_Camera(const QString &payload)
{
	emit Signal_Remote_Write(
		c_Variable::getInstance().g_Communicate_DB.value("Pre_Scan_120_IP").toString("192.168.6.34"),
		c_Variable::getInstance().g_Communicate_DB.value("Pre_Scan_120_Port").toInt(8000),
		payload);
}

/*************************************************************************************************************************************************
**Function:PHOTO 超时重发判定（2026-10-28 用户定稿）
**  发送 PHOTO 后 6 秒内未收到 PHOTO&COMPLETE → 自动重发同帧；
**  重发 3 次仍未收到 → 停止重发并报图像采集失败。
*************************************************************************************************************************************************/
void c_Lczh_Remote::On_Photo_Retry_Timeout()
{
	if (!m_PhotoPending) { return; }
	m_PhotoRetryCount++;
	if (m_PhotoRetryCount <= 3) {
		c_Log::Warn("SCAN", "Photo", QString("retry send #%1 name=%2").arg(m_PhotoRetryCount).arg(m_LastPhotoName));
		emit Status(m_Camera_num + QString("采集超时，自动重发第 %1 次").arg(m_PhotoRetryCount));
		Send_To_Camera(m_PhotoPendingFrame);	// 重发同帧（与机械臂当前轨迹一致的原始 PHOTO 帧）
		if (m_PhotoRetryTimer) { m_PhotoRetryTimer->start(6000); }
	}
	else {
		m_PhotoPending = false;
		c_Log::Error("SCAN", "Photo", QString("failed after 3 retries name=%1").arg(m_LastPhotoName));
		emit Status(m_Camera_num + "图像采集失败：重发 3 次未收到 PHOTO&COMPLETE");
	}
}

/*************************************************************************************************************************************************
**Function:回机械臂完成应答（2026-12-03 用户定稿）
**  相机 PHOTO&COMPLETE 后：先完成 MySql 图像入队与上传成功（MySql Photo_Uploaded 信号驱动），
**  再向机械臂回 <COMPLETE><T1>!——机械臂等待应答期间 MySql 上传已闭环。
**  非巡检路径（无 MySql 上传）由 On_Camera_Feedback 直接调用本槽。
*************************************************************************************************************************************************/
void c_Lczh_Remote::Send_Arm_Complete(QString fname)
{
	c_Log::Info("SCAN", "Feedback", QString("MySql uploaded name=%1 → send <COMPLETE><T1>! to arm").arg(fname));
	emit Signal_Tran_Write("<COMPLETE><T1>!");
}

/*************************************************************************************************************************************************
**Function:断开所有设备连接
*************************************************************************************************************************************************/
void c_Lczh_Remote::Disconnect_Device()
{
	emit Signal_Remote_Disconnect();
	emit Signal_Monitor_Disconnect();
	emit Signal_Tran_Disconnect();
}

/*************************************************************************************************************************************************
**Function:CGXi TCP数据到达 - 粘包处理，按 ! 分割完整消息
*************************************************************************************************************************************************/
void c_Lczh_Remote::On_CGXi_Data(QByteArray data)
{
	// TCP 粘包处理：追加到缓冲区，按 ! 分割完整消息
	m_CGXi_Buffer.append(data);
	int pos;
	while ((pos = m_CGXi_Buffer.indexOf('!')) >= 0) {
		QByteArray msg = m_CGXi_Buffer.left(pos + 1);
		m_CGXi_Buffer.remove(0, pos + 1);
		On_CGXi_Message(msg);
	}
}

/*************************************************************************************************************************************************
**Function:CGXi完整消息处理 - 解析START/CHANGE/PHOTO/FINISH指令
*************************************************************************************************************************************************/
void c_Lczh_Remote::On_CGXi_Message(QByteArray buffer)
{
	// 校验：原始字节非空
	if (buffer.isEmpty()) { emit Status(m_Camera_num + "CGXi消息：空数据"); return; }
	// 校验：UTF-8解码
	QString msg = QString::fromUtf8(buffer).trimmed();
	if (msg.isEmpty()) { emit Status(m_Camera_num + "CGXi消息：UTF-8解码失败"); return; }

	if (msg == QLatin1String("START&!")) {	// 2026-10-27 WW2：QLatin1String 免 UTF-16 临时转换（热路径）
		// 2026-10-27 现场：日志补全——机械臂 START 脚本（每轨迹调用前）→ 准备采集指令
		c_Log::Info("SCAN", "Cmd", "recv START&! from arm");
		{	// 2026-10-24 CC/T86：workState 写侧持锁（原无锁别名写为数据竞争）
			QWriteLocker locker(&c_Variable::g_lock);
			c_Variable::getInstance().g_Work_DB.workState = 2;
		}

		// 2026-10-24 CC：读侧持锁字段快照（g_Work_DB 跨线程读写，锁外直读 QString 有 COW 引用计数竞争风险）
		QString sendUnit, carType, wheelsetKind, taskId;
		{
			QReadLocker locker(&c_Variable::g_lock);
			sendUnit     = c_Variable::getInstance().g_Work_DB.sendUnit;
			carType      = c_Variable::getInstance().g_Work_DB.carType;
			wheelsetKind = c_Variable::getInstance().g_Work_DB.wheelsetKind;
			taskId       = c_Variable::getInstance().g_Work_DB.taskId;
		}
		if (sendUnit.isEmpty() || carType.isEmpty() || wheelsetKind.isEmpty() || taskId.isEmpty()) {
			// 2026-10-27 现场：空值拒绝（协议 START 字段缺失会发畸形帧污染采集软件）
			emit Status(m_Camera_num + "CGXi消息：START指令缺少WEB任务字段");
			return;
		}

		// 2026-11-06 用户定稿：弃用 startTime——用 taskId 前 12 位（yyyyMMddHHmm）代替
		// 第5段=车型轮对类型；remove 空白为防御（指令入口已禁，双保险）
		QString cmd = QString("START&%1&%2&%3&%4%5&%6")
			.arg(sendUnit)
			.arg(taskId.left(8))
			.arg(taskId.mid(8, 4))
			.arg(carType)
			.arg(wheelsetKind)
			.arg(taskId);
		Send_To_Camera(cmd.remove(QRegExp("\\s")));	// 2026-10-27 用户定稿：所有指令均无空格；WW1 目标地址收敛
	}
	else if (msg.startsWith("CHANG&GAIN&")) {
		// 校验：以 ! 结尾
		if (!msg.endsWith('!')) { emit Status(m_Camera_num + "CGXi消息：CHANG指令缺少结束符"); return; }
		// 校验：包含 &PHOTO& 段
		int photoIdx = msg.indexOf("&PHOTO&");
		if (photoIdx < 0) { emit Status(m_Camera_num + "CGXi消息：CHANGE指令缺少PHOTO段"); return; }

		QString s = msg.left(msg.length() - 1);
		const QStringList parts = s.split('&');	// 2026-10-27 VV1：split 结果只读，const 固化
		if (parts.size() < 5) { emit Status(m_Camera_num + "CGXi消息：CHANGE指令字段数不足"); return; }

		// 校验：GAIN值
		bool gainOk = false;
		int gain = parts[2].toInt(&gainOk);
		if (!gainOk || gain < 0 || gain > 100) { emit Status(m_Camera_num + "CGXi消息：增益值无效"); return; }
		{	// 2026-10-24 CC/T86：currentGain 写侧持锁
			QWriteLocker locker(&c_Variable::g_lock);
			c_Variable::getInstance().g_Work_DB.currentGain = gain;
		}

		// 校验：PHOTO参数段 (prog-part1-part2-point)
		const QStringList photo = parts[4].split('-');	// 2026-10-27 VV1：split 结果只读，const 固化
		if (photo.size() < 4) { emit Status(m_Camera_num + "CGXi消息：PHOTO参数段格式错误"); return; }

		bool progOk = false;
		int prog = photo[0].toInt(&progOk);
		if (!progOk || prog < 0) { emit Status(m_Camera_num + "CGXi消息：程序索引无效"); return; }

		if (photo[1].isEmpty() || photo[2].isEmpty() || photo[3].isEmpty()) {
			emit Status(m_Camera_num + "CGXi消息：部件名称或巡检点序号为空");
			return;
		}

		// 2026-10-27 现场定稿：字段与分隔符严格控制——机械臂消息段白名单校验（仅字母/数字/点），
		// 禁 &（协议帧分隔符）/空格/-（文件名段分隔符），防污染图像文件名/采集软件/数据库
		{
			bool segOk = true;
			QStringList segs = (QStringList() << photo[1] << photo[2] << photo[3]);
			for (int i = 0; i < segs.size() && segOk; i++) {
				const QString &seg = segs.at(i);
				for (int j = 0; j < seg.size(); j++) {
					QChar ch = seg.at(j);
					if (!(ch.isLetterOrNumber() || ch == '.')) { segOk = false; break; }
				}
			}
			if (!segOk) {
				emit Status(m_Camera_num + "CGXi消息：PHOTO参数段含非法字符（仅允许字母/数字/点）：" + parts[4]);
				return;
			}
		}
		// 2026-11-05 用户定稿：同一轨迹内一级部件字段变化是正常的（机械臂按巡检点切换零部件），
		// 不再告警；仅记录变化日志供调试（m_LastPart1 以 FINISH 为轨迹边界复位）
		if (!m_LastPart1.isEmpty() && photo[1] != m_LastPart1) {
			c_Log::Info("SCAN", "Field", QString("part1 changed %1→%2 in one track (normal)").arg(m_LastPart1, photo[1]));
		}
		m_LastPart1 = photo[1];

		{	// 2026-10-24 CC/T86：采集参数写侧持锁
			QWriteLocker locker(&c_Variable::g_lock);
			c_Variable::getInstance().g_Work_DB.currentProg = prog;
			c_Variable::getInstance().g_Work_DB.currentPart1 = photo[1];
			c_Variable::getInstance().g_Work_DB.currentPart2 = photo[2];
			c_Variable::getInstance().g_Work_DB.currentPointStr = photo[3];
		}

		// 2026-10-24 CC：读侧持锁字段快照
		int curGain;
		QString wheelsetNo, axleNo, startTime, repairLevel, sendUnit, carType, wheelsetKind;
		{
			QReadLocker locker(&c_Variable::g_lock);
			curGain    = c_Variable::getInstance().g_Work_DB.currentGain;
			wheelsetNo = c_Variable::getInstance().g_Work_DB.wheelsetNo;
			axleNo     = c_Variable::getInstance().g_Work_DB.axleNo;
			startTime  = c_Variable::getInstance().g_Work_DB.startTime;
			repairLevel = c_Variable::getInstance().g_Work_DB.repairLevel;
			sendUnit   = c_Variable::getInstance().g_Work_DB.sendUnit;
			carType    = c_Variable::getInstance().g_Work_DB.carType;		// 2026-10-26 协议：PHOTO 第2段
			wheelsetKind = c_Variable::getInstance().g_Work_DB.wheelsetKind;	// 2026-10-26 协议：PHOTO 第2段
		}

		// 2026-12-01 用户定稿：按采集协议每次 PHOTO 前必发增益调整指令（先增益后采集）——
		// 原 m_LastGain 去重（增益值不变跳过 CHANGE）致相机增益未生效，去重逻辑已移除
		c_Log::Info("SCAN", "Cmd", QString("send CHANGE gain=%1").arg(curGain));
		Send_To_Camera(QString("CHANGE&GAIN&%1&T1").arg(curGain).remove(QRegExp("\\s")));	// 2026-10-27 用户定稿：所有指令均无空格；WW1 收敛；2026-12-01 定稿：&T1 追加+每帧必发
		// 2026-10-27 现场定稿：增益调整与图像采集指令间间隔 50ms——
		// **非阻塞延时**（singleShot 延迟 PHOTO 发送，不嵌套事件循环、不阻塞线程）
		QTimer::singleShot(50, this, [this]() {
			Send_Photo_Now();
		});
	}
	else if (msg == QLatin1String("PHOTO&FINISH!")) {
		// 无需额外校验，直接转发；2026-10-27 现场：日志补全——机械臂 FINISH 脚本（轨迹最后一步）→ 采集结束指令
		c_Log::Info("SCAN", "Cmd", "recv PHOTO&FINISH! from arm → send finish");
		m_LastPart1.clear();	// 2026-11-05 轨迹边界复位一级部件变化日志（现场机械臂不发 START&!，以 FINISH 为边界）
		// 2026-10-28 用户定稿：轨迹结束停重发（异常场景：机械臂已结束但相机未回 COMPLETE，不再重发）
		// 2026-11-06 修正：不置 m_PhotoPending=false——迟到的 COMPLETE 仍应处理（防成功采集丢失）；
		// 仅停重发定时器即可（pending 残留 true 无害，下一轨迹 PHOTO 发送时覆盖）
		if (m_PhotoRetryTimer) { m_PhotoRetryTimer->stop(); }
		Send_To_Camera("PHOTO&FINISH");	// WW1 收敛（固定帧无空格）
		{	// 2026-10-24 CC/T86：currentPos 写侧持锁（原无锁别名写为数据竞争）
			QWriteLocker locker(&c_Variable::g_lock);
			c_Variable::getInstance().g_Work_DB.currentPos++;
		}
	}
	else {
		emit Status(m_Camera_num + "CGXi消息：未知指令 -> " + msg);
	}
}

/*************************************************************************************************************************************************
**Function:相机反馈消息处理 - 解析PHOTO&COMPLETE/ERROR
*************************************************************************************************************************************************/
void c_Lczh_Remote::On_Camera_Feedback(QString msg)
{
	// 校验：非空
	if (msg.isEmpty()) { emit Status(m_Camera_num + "相机反馈：空消息"); return; }

	// 2026-10-28 FFF 用户定稿：相机心跳（CAMERA&OK/CAMERA&ERROR）判定与去重由业务层处理——
	// 采集软件 100ms 高频心跳，仅状态变化才写全局+日志（防持续刷屏）
	if (msg.startsWith(QLatin1String("CAMERA"))) {
		QStringList segs = msg.split('&', QString::SkipEmptyParts);	// 2026-10-24 重构 T29：Qt 5.15 起弃用，升级时改 Qt::SkipEmptyParts
		bool ok = (segs.size() > 1 && segs.at(1) == QLatin1String("OK"));
		int okInt = ok ? 1 : 0;	// 2026-10-27 修正 C4805：bool 与 int 混合比较警告
		if (okInt != m_LastCameraOk) {
			m_LastCameraOk = okInt;
			{
				QWriteLocker locker(&c_Variable::g_lock);
				c_Variable::getInstance().g_Prec_Scan_120.Camera_Ok = ok;
			}
			c_Log::Info("SCAN", "Camera", ok ? "status=ok" : "status=error");
			emit Status(ok ? m_Camera_num + "相机状态：正常（CAMERA&OK）" : m_Camera_num + "相机状态：异常（CAMERA&ERROR）");
		}
		return;
	}

	if (msg == QLatin1String("PHOTO&COMPLETE")) {
		// 2026-11-06 去重：仅在途 PHOTO（m_PhotoPending）的 COMPLETE 才处理——
		// 相机对重发帧/重复帧补发 COMPLETE 时 pending 已 false，忽略防 MySql 重复入队
		//（现场：MySql 图像数量与 COMPLETE 次数不一致）
		if (!m_PhotoPending) {
			c_Log::Warn("SCAN", "Feedback", "recv PHOTO&COMPLETE but no pending (duplicate ignored)");
			return;
		}
		// 2026-10-28 用户定稿：收到完成反馈 → 停重发定时器（在途 PHOTO 闭环）
		m_PhotoPending = false;
		if (m_PhotoRetryTimer) { m_PhotoRetryTimer->stop(); }
		// 2026-10-25 L：采集完成（只记录，不改变转发/计数逻辑）
		c_Log::Info("SCAN", "Feedback", QString("recv PHOTO&COMPLETE name=%1").arg(m_LastPhotoName));
		// 2026-11-06 用户定稿：只有轮对质检过程中采集的图才上传 MySql——
		// 非巡检时收到 COMPLETE 不触发上传（不计数、不发 Photo_Completed）
		if (c_Variable::getInstance().g_Work.Connected) {
			{	// 2026-10-24 T86：totalImages 跨线程读，写侧持写锁
				QWriteLocker locker(&c_Variable::g_lock);
				c_Variable::getInstance().g_Work_DB.totalImages += 4;
			}
			// 2026-12-03 用户定稿：先完成 MySql 图像入队与上传成功，再回 <COMPLETE><T1>! 给机械臂——
			// Photo_Completed → MySql 插库成功后 Photo_Uploaded → Send_Arm_Complete 回机械臂
			// 2026-11-06 详细日志：采集完成（经 Status 桥接写入左精扫消息.log）
			emit Status(m_Camera_num + QString("采集完成：name=%1（MySql 入队，上传成功后回机械臂）").arg(m_LastPhotoName));
			emit Photo_Completed(m_LastPhotoName);	// 2026-08-19 修复：精确匹配分支补齐 MySQL 入库回调
		}
		else {
			c_Log::Info("SCAN", "Feedback", QString("COMPLETE name=%1 but not inspecting (skip MySql, reply arm directly)").arg(m_LastPhotoName));
			emit Signal_Tran_Write("<COMPLETE><T1>!");	// 2026-12-03：非巡检无 MySql 上传，直接回机械臂
		}
	}
	else if (msg.startsWith(QLatin1String("PHOTO&COMPLETE"))) {
		// 带有额外后缀的 COMPLETE（如含文件名），仍视为成功
		// 2026-11-06 去重：同在途 PHOTO 校验（重复 COMPLETE 忽略）
		if (!m_PhotoPending) {
			c_Log::Warn("SCAN", "Feedback", "recv PHOTO&COMPLETE* but no pending (duplicate ignored)");
			return;
		}
		// 2026-10-28 用户定稿：收到完成反馈 → 停重发定时器
		m_PhotoPending = false;
		if (m_PhotoRetryTimer) { m_PhotoRetryTimer->stop(); }
		c_Log::Info("SCAN", "Feedback", QString("recv PHOTO&COMPLETE* name=%1").arg(m_LastPhotoName));
		// 2026-11-06 用户定稿：非巡检时 COMPLETE 不触发上传（不计数、不发 Photo_Completed）
		if (c_Variable::getInstance().g_Work.Connected) {
			{	// 2026-10-24 T86：totalImages 跨线程读，写侧持写锁
				QWriteLocker locker(&c_Variable::g_lock);
				c_Variable::getInstance().g_Work_DB.totalImages += 4;
			}
			// 2026-12-03 用户定稿：先完成 MySql 上传成功再回机械臂（同精确分支）
			emit Status(m_Camera_num + QString("采集完成：name=%1（带后缀 COMPLETE，MySql 入队，上传成功后回机械臂）").arg(m_LastPhotoName));
			emit Photo_Completed(m_LastPhotoName);
		}
		else {
			c_Log::Info("SCAN", "Feedback", QString("COMPLETE* name=%1 but not inspecting (skip MySql, reply arm directly)").arg(m_LastPhotoName));
			emit Signal_Tran_Write("<COMPLETE><T1>!");	// 2026-12-03：非巡检无 MySql 上传，直接回机械臂
		}
	}
	else if (msg == QLatin1String("PHOTO&ERROR")) {
		// 2026-10-25 L：采集失败 ERROR（只记录；2026-11-06 定稿：不触发 MySql 缓存）
		c_Log::Error("SCAN", "Feedback", QString("recv PHOTO&ERROR name=%1").arg(m_LastPhotoName));
		emit Status(m_Camera_num + "相机反馈：采集失败");
	}
	else if (msg.startsWith(QLatin1String("PHOTO&ERROR"))) {
		c_Log::Error("SCAN", "Feedback", QString("recv PHOTO&ERROR* name=%1").arg(m_LastPhotoName));
		emit Status(m_Camera_num + "相机反馈：采集错误");
	}
	else {
		// 2026-10-25 L：未知消息 WARN（只记录；msg 为相机反馈短消息，无敏感内容）
		c_Log::Warn("SCAN", "Feedback", "recv unknown");
		emit Status(m_Camera_num + "相机反馈：未知消息 -> " + msg);
	}
}
