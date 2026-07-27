import React, { useEffect, useState } from 'react';
import { initializeApp } from 'firebase/app';
import { getDatabase, ref, onValue, query, limitToLast } from 'firebase/database';
import './App.css'; 

// Cấu hình Firebase THẬT của ông
const firebaseConfig = {
  apiKey: "AIzaSyDHPJ-GvGz1uLX4iOVOZFJy7jcZwQRCKw",
  authDomain: "do-khong-khi-bao-khoi-ga.firebaseapp.com",
  databaseURL: "https://do-khong-khi-bao-khoi-ga-default-rtdb.firebaseio.com",
  projectId: "do-khong-khi-bao-khoi-ga",
  storageBucket: "do-khong-khi-bao-khoi-ga.appspot.com",
  messagingSenderId: "278999997992",
  appId: "1:278999997992:web:12e67afefee7bc61f89f1d",
  measurementId: "G-3XCX802RQG"
};

const app = initializeApp(firebaseConfig);
const database = getDatabase(app);

function App() {
  const [sensorData, setSensorData] = useState({
    temperature: 0,
    humidity: 0,
    pressure: 0,
    gas: 0,
    MAC_Addr: '--:--:--:--:--:--',
    timeSent: 0
  });

  const [climateHistory, setClimateHistory] = useState([]);
  const [smokeAlerts, setSmokeAlerts] = useState([]);

  // Hàm chuyển đổi Timestamp chạy ngầm của ESP32 sang Giờ thực tế dựa trên thời gian thực của máy tính/trình duyệt
  const formatRealTime = (espUptimeSeconds) => {
    // Lấy mốc thời gian hiện tại của trình duyệt trừ đi lượng uptime để ra thời gian chạy thực tế của bản ghi
    const now = new Date();
    const currentUptime = sensorData.timeSent || espUptimeSeconds; 
    const diffSeconds = currentUptime - espUptimeSeconds;
    const recordTime = new Date(now.getTime() - diffSeconds * 1000);

    const hh = String(recordTime.getHours()).padStart(2, '0');
    const mm = String(recordTime.getMinutes()).padStart(2, '0');
    const dd = String(recordTime.getDate()).padStart(2, '0');
    const month = String(recordTime.getMonth() + 1).padStart(2, '0');
    const yyyy = recordTime.getFullYear();

    return `${hh}:${mm} - ${dd}/${month}/${yyyy}`;
  };

  useEffect(() => {
    // 1. Lấy dữ liệu Realtime hiện tại
    const dataRef = ref(database, 'sensors/current'); 
    const unsubscribe = onValue(dataRef, (snapshot) => {
      const data = snapshot.val();
      if (data) {
        setSensorData({
          temperature: data.temperature || 0,
          humidity: data.humidity || 0,
          pressure: data.pressure || 0,
          gas: data.gas || 0,
          MAC_Addr: data.MAC_Addr || '--',
          timeSent: data.timeSent || 0
        });
      }
    });

    // 2. Kéo dữ liệu Lịch sử khí hậu (Hiển thị dạng Bảng)
    const historyRef = query(ref(database, 'sensors/history'), limitToLast(20));
    const unsubscribeHistory = onValue(historyRef, (snapshot) => {
      const data = snapshot.val();
      if (data) {
        const list = Object.keys(data).map(key => ({
          id: key,
          ...data[key],
          formattedTime: formatRealTime(data[key].timestamp || 0)
        })).reverse(); // Đảo ngược để dữ liệu mới nhất lên đầu bảng
        setClimateHistory(list);
      }
    });

    // 3. Kéo dữ liệu Nhật ký cảnh báo khói (Hiển thị dạng Bảng)
    const alertsRef = query(ref(database, 'sensors/alerts'), limitToLast(20));
    const unsubscribeAlerts = onValue(alertsRef, (snapshot) => {
      const data = snapshot.val();
      if (data) {
        const list = Object.keys(data).map(key => ({
          id: key,
          ...data[key],
          formattedTime: formatRealTime(data[key].timestamp || 0)
        })).reverse(); // Đảo ngược để sự cố mới nhất lên đầu
        setSmokeAlerts(list);
      }
    });

    return () => {
      unsubscribe();
      unsubscribeHistory();
      unsubscribeAlerts();
    };
  }, [sensorData.timeSent]);

  // Logic đổi màu theo mức nhiệt độ
  const getTempStatus = (t) => {
    if (t < 32) return { text: "Trời không nóng", color: "#27ae60", bg: "#f4f9f4" };
    if (t >= 32 && t < 35) return { text: "Hơi nóng", color: "#f39c12", bg: "#fef9e7" };
    return { text: "Cảnh báo nắng nóng", color: "#d35400", bg: "#fdf2e9" };
  };

  // Logic đổi màu theo mức độ ẩm
  const getHumdStatus = (h) => {
    if (h < 70) return { text: "Lý tưởng", color: "#2ecc71", bg: "#eafaf1" };
    return { text: "Ẩm cao", color: "#3498db", bg: "#ebf5fb" };
  };

  // Logic đổi màu theo mức khí Gas / Khói ADC
  const getGasStatus = (gasVal) => {
    if (gasVal < 110) return { text: "An toan", color: "#2ecc71", bg: "#ffffff" };
    if (gasVal < 150) return { text: "Chu y", color: "#f1c40f", bg: "#fffdf0" };
    return { text: "Nguy hiem", color: "#e74c3c", bg: "#fdedec" };
  };

  const tStatus = getTempStatus(sensorData.temperature);
  const hStatus = getHumdStatus(sensorData.humidity);
  const gStatus = getGasStatus(sensorData.gas);

  return (
    <div className="app-container" style={{ padding: '20px', fontFamily: 'Arial, sans-serif', backgroundColor: '#f5f6fa' }}>
      <header className="web-header" style={{ textAlign: 'center', marginBottom: '20px' }}>
        <h1 style={{ color: '#2c3e50' }}>HUST AIR QUALITY & SMOKE MONITOR</h1>
      </header>

      <div className="device-info" style={{ textAlign: 'center', marginBottom: '20px', color: '#7f8c8d' }}>
        <p><strong>Thiết bị MAC:</strong> {sensorData.MAC_Addr} | <strong>Uptime:</strong> {sensorData.timeSent}s</p>
      </div>

      {/* Grid hiển thị các khối Realtime */}
      <div className="cards-grid" style={{ display: 'grid', gridTemplateColumns: 'repeat(auto-fit, minmax(220px, 1fr))', gap: '20px', marginBottom: '40px' }}>
        <div className="card" style={{ padding: '15px', borderRadius: '8px', border: `2px solid ${tStatus.color}`, backgroundColor: tStatus.bg }}>
          <div style={{ color: tStatus.color, fontWeight: 'bold' }}>Temperature</div>
          <div style={{ fontSize: '24px', margin: '10px 0', color: tStatus.color }}>{`🌡️ ${sensorData.temperature.toFixed(2)} °C`}</div>
          <span style={{ fontSize: '14px' }}>{tStatus.text}</span>
        </div>

        <div className="card" style={{ padding: '15px', borderRadius: '8px', border: `2px solid ${hStatus.color}`, backgroundColor: hStatus.bg }}>
          <div style={{ color: hStatus.color, fontWeight: 'bold' }}>Humidity</div>
          <div style={{ fontSize: '24px', margin: '10px 0', color: hStatus.color }}>{`💧 ${sensorData.humidity.toFixed(2)} %`}</div>
          <span style={{ fontSize: '14px' }}>{hStatus.text}</span>
        </div>

        <div className="card" style={{ padding: '15px', borderRadius: '8px', border: '2px solid #16a085', backgroundColor: '#f4fbf9' }}>
          <div style={{ color: '#16a085', fontWeight: 'bold' }}>Pressure</div>
          <div style={{ fontSize: '24px', margin: '10px 0', color: '#16a085' }}>{`⏲️ ${sensorData.pressure.toFixed(2)} hPa`}</div>
          <span style={{ fontSize: '14px' }}>Bình thường</span>
        </div>

        <div className="card" style={{ padding: '15px', borderRadius: '8px', border: `2px solid ${gStatus.color}`, backgroundColor: gStatus.bg }}>
          <div style={{ color: gStatus.color, fontWeight: 'bold' }}>Gas / Smoke Status</div>
          <div style={{ fontSize: '24px', margin: '10px 0', color: gStatus.color }}>{`💨 ${sensorData.gas} ADC`}</div>
          <span style={{ fontSize: '14px' }}>{gStatus.text}</span>
        </div>
      </div>

      <hr style={{ border: '0', height: '1px', background: '#dcdde1', margin: '40px 0' }} />

      {/* KHU VỰC CÁC BẢNG LỊCH SỬ CHUYÊN NGHIỆP */}
      <div style={{ display: 'grid', gridTemplateColumns: 'repeat(auto-fit, minmax(450px, 1fr))', gap: '30px' }}>
        
        {/* BẢNG 1: LỊCH SỬ QUAN TRẮC MÔI TRƯỜNG */}
        <div style={{ background: '#fff', padding: '20px', borderRadius: '8px', boxShadow: '0 4px 6px rgba(0,0,0,0.05)' }}>
          <h3 style={{ color: '#2c3e50', borderBottom: '2px solid #3498db', paddingBottom: '10px', marginTop: 0 }}>
            📋 Lịch Sử Khí Hậu (Định kỳ 30 phút)
          </h3>
          <div style={{ maxHeight: '400px', overflowY: 'auto' }}>
            <table style={{ width: '100%', borderCollapse: 'collapse', textAlign: 'left' }}>
              <thead>
                <tr style={{ background: '#f1f2f6', borderBottom: '2px solid #ced6e0' }}>
                  <th style={{ padding: '10px' }}>Thời Gian</th>
                  <th style={{ padding: '10px' }}>Nhiệt Độ</th>
                  <th style={{ padding: '10px' }}>Độ Ẩm</th>
                  <th style={{ padding: '10px' }}>Áp Suất</th>
                </tr>
              </thead>
              <tbody>
                {climateHistory.length === 0 ? (
                  <tr><td colSpan="4" style={{ padding: '10px', textAlign: 'center', color: '#7f8c8d' }}>Chưa có dữ liệu lịch sử...</td></tr>
                ) : (
                  climateHistory.map((row) => (
                    <tr key={row.id} style={{ borderBottom: '1px solid #f1f2f6' }}>
                      <td style={{ padding: '10px', fontWeight: 'bold', color: '#2f3542' }}>{row.formattedTime}</td>
                      <td style={{ padding: '10px', color: '#ff6384' }}>{row.temperature?.toFixed(2)} °C</td>
                      <td style={{ padding: '10px', color: '#36a2eb' }}>{row.humidity?.toFixed(2)} %</td>
                      <td style={{ padding: '10px', color: '#16a085' }}>{row.pressure?.toFixed(2)} hPa</td>
                    </tr>
                  ))
                )}
              </tbody>
            </table>
          </div>
        </div>

        {/* BẢNG 2: NHẬT KÝ SỰ CỐ / CẢNH BÁO KHÓI */}
        <div style={{ background: '#fff', padding: '20px', borderRadius: '8px', boxShadow: '0 4px 6px rgba(0,0,0,0.05)' }}>
          <h3 style={{ color: '#2c3e50', borderBottom: '2px solid #e74c3c', paddingBottom: '10px', marginTop: 0 }}>
            ⚠️ Nhật Ký Cảnh Báo Khói & Sự Cố
          </h3>
          <div style={{ maxHeight: '400px', overflowY: 'auto' }}>
            <table style={{ width: '100%', borderCollapse: 'collapse', textAlign: 'left' }}>
              <thead>
                <tr style={{ background: '#f1f2f6', borderBottom: '2px solid #ced6e0' }}>
                  <th style={{ padding: '10px' }}>Thời Gian</th>
                  <th style={{ padding: '10px' }}>Sự Kiện</th>
                  <th style={{ padding: '10px' }}>Giá Trị Khói</th>
                </tr>
              </thead>
              <tbody>
                {smokeAlerts.length === 0 ? (
                  <tr><td colSpan="3" style={{ padding: '10px', textAlign: 'center', color: '#7f8c8d' }}>Hệ thống an toàn, chưa ghi nhận sự cố cháy nào.</td></tr>
                ) : (
                  smokeAlerts.map((row) => {
                    const isDanger = row.event !== "AN TOAN";
                    return (
                      <tr key={row.id} style={{ borderBottom: '1px solid #f1f2f6', backgroundColor: isDanger ? '#fff5f5' : '#f4fbf7' }}>
                        <td style={{ padding: '10px', fontWeight: 'bold', color: '#2f3542' }}>{row.formattedTime}</td>
                        <td style={{ padding: '10px', fontWeight: 'bold', color: isDanger ? '#e74c3c' : '#2ecc71' }}>
                          {isDanger ? `🚨 ${row.event}` : `✅ ${row.event}`}
                        </td>
                        <td style={{ padding: '10px', color: '#34495e' }}>{row.adc_value} ADC</td>
                      </tr>
                    );
                  })
                )}
              </tbody>
            </table>
          </div>
        </div>

      </div>
    </div>
  );
}

export default App;
