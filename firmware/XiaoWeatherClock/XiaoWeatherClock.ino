#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <cJSON.h>
#include <time.h>
#include <sys/time.h>
#include <math.h>
#include <driver/gpio.h>
#include <qrcode.h>
#include "EPD_1in54g.h"
#include "ClockCanvas.h"
#include "SetupPage.h"
#include "ButtonInput.h"
#include "RefreshPolicy.h"

static constexpr uint32_t RefreshMs = 300000;
static constexpr double Latitude = 24.827236, Longitude = 121.775160;
static const char *ApName = "epaper-clock";
static const char *TimeZone = "CST-8"; // Taiwan UTC+8, no daylight saving.
static const char *WeatherURL = "https://api.open-meteo.com/v1/forecast?latitude=24.827236&longitude=121.775160&current=temperature_2m,relative_humidity_2m&timeformat=unixtime&timezone=Asia%2FTaipei&forecast_days=1";

struct Settings { char ssid[33] = {}; char pass[65] = {}; uint32_t revision = 0; };
struct Weather { double temperature = 0, humidity = 0; time_t timestamp = 0, fetched = 0; bool valid = false; };
struct State {
  Weather weather;
  bool busy = false, connected = false, configured = false, drawn = false, displayOK = false;
  bool renderRequested = true, fetchRequested = true, setupRequested = false;
  bool rotation180 = false, appliedRotation180 = false;
  uint32_t nextDisplay = 0, displayFinishedMs = 0, displayMs = 0;
  uint32_t busyLowSamples = 0, busyEdges = 0;
  char status[24] = "SETUP", error[96] = {}, lastDisplay[24] = {};
};
static Settings settings;
static State state;
static Preferences prefs;
static WebServer server(80);
static SemaphoreHandle_t mutex;
static ClockCanvas canvas;
static String apPassword, token, serialInput;
static uint32_t displayBusyLow = 0, displayBusyEdges = 0;
static int previousBusy = -1;

int DEV_Read(UWORD pin) {
  const int value=digitalRead(pin);
  if(pin==EPD_BUSY_PIN){
    if(!value)++displayBusyLow;
    if(value!=previousBusy){
      if(previousBusy!=-1)++displayBusyEdges;
      previousBusy=value;
      Serial.printf("BUSY level=%d ms=%lu\n",value,(unsigned long)millis());
    }
  }
  return value;
}

struct Guard { Guard(){xSemaphoreTake(mutex,portMAX_DELAY);} ~Guard(){xSemaphoreGive(mutex);} };
static bool due(uint32_t now, uint32_t deadline) { return int32_t(now - deadline) >= 0; }
static bool timeValid() { return time(nullptr) >= 1704067200; }
static void stamp(time_t t, char *out, size_t n, const char *format = "%Y-%m-%d %H:%M") {
  if (t < 1704067200) { if (n) out[0] = 0; return; }
  tm v; localtime_r(&t, &v); strftime(out,n,format,&v);
}
static bool stale(const Weather &w) {
  const time_t now = time(nullptr);
  return !w.valid || now < w.timestamp || now - w.timestamp > 3600 || now - w.fetched > 1800;
}
static void setStatus(const char *s, const char *error = "") {
  Guard g; strlcpy(state.status,s,sizeof(state.status));strlcpy(state.error,error,sizeof(state.error));
}
static String randomKey() {
  char b[13]; snprintf(b,sizeof(b),"%06lX%06lX",(unsigned long)(esp_random()&0xffffff),(unsigned long)(esp_random()&0xffffff));return String(b);
}
static void sendText(int code, const char *text) {
  server.sendHeader("Cache-Control","no-store");server.send(code,"text/plain; charset=utf-8",text);
}
static bool authorized() {
  if (!server.hasArg("token") || server.arg("token") != token) { sendText(403,"請重新開啟設定頁後再試。");return false; }return true;
}
static uint32_t secondsRemaining(const State &s) {
  const bool rotating=clock_refresh::rotationPending(s.drawn,s.rotation180,s.appliedRotation180);
  if(rotating || (s.renderRequested && s.drawn))
    return (clock_refresh::waitMs(millis(),s.displayFinishedMs,s.drawn,rotating)+999)/1000;
  const uint32_t target = s.nextDisplay;
  const int32_t remaining = int32_t(target - millis());return remaining > 0 ? (uint32_t(remaining)+999)/1000 : 0;
}
static String statusJSON() {
  State s;Settings cfg;{Guard g;s=state;cfg=settings;}
  cJSON *j=cJSON_CreateObject();
  cJSON_AddStringToObject(j,"version","1.3");cJSON_AddStringToObject(j,"board","XIAO ESP32C3");
  const bool displayFailed=s.drawn&&!s.displayOK;
  cJSON_AddStringToObject(j,"city","宜蘭礁溪");cJSON_AddStringToObject(j,"status",displayFailed?"DISPLAY_ERROR":s.status);
  cJSON_AddStringToObject(j,"error",displayFailed?"未讀到正常刷新訊號，請檢查電子紙電源與接線":s.error);cJSON_AddStringToObject(j,"ssid",cfg.ssid);
  cJSON_AddBoolToObject(j,"connected",s.connected);cJSON_AddBoolToObject(j,"time_valid",timeValid());
  char b[24];stamp(time(nullptr),b,sizeof(b));cJSON_AddStringToObject(j,"time",b);
  stamp(s.weather.timestamp,b,sizeof(b));cJSON_AddStringToObject(j,"weather_time",b);
  cJSON_AddStringToObject(j,"last_display",s.lastDisplay);
  if(s.weather.valid){cJSON_AddNumberToObject(j,"temperature",s.weather.temperature);cJSON_AddNumberToObject(j,"humidity",s.weather.humidity);}
  else{cJSON_AddNullToObject(j,"temperature");cJSON_AddNullToObject(j,"humidity");}
  cJSON_AddBoolToObject(j,"stale",stale(s.weather));cJSON_AddBoolToObject(j,"busy",s.busy);
  cJSON_AddBoolToObject(j,"configured",s.configured);cJSON_AddNumberToObject(j,"next_refresh_seconds",secondsRemaining(s));
  cJSON_AddBoolToObject(j,"display_ok",s.drawn&&s.displayOK);
  cJSON_AddNumberToObject(j,"rotation",s.rotation180?180:0);
  cJSON_AddNumberToObject(j,"applied_rotation",s.appliedRotation180?180:0);
  cJSON_AddBoolToObject(j,"rotation_pending",s.drawn&&s.rotation180!=s.appliedRotation180);
  cJSON_AddBoolToObject(j,"boot_pressed",digitalRead(9)==LOW);
  cJSON_AddNumberToObject(j,"rotation_gap_seconds",clock_refresh::RotationGapMs/1000);
  cJSON_AddNumberToObject(j,"display_ms",s.displayMs);cJSON_AddNumberToObject(j,"heap",ESP.getFreeHeap());
  cJSON_AddNumberToObject(j,"busy_low_samples",s.busyLowSamples);cJSON_AddNumberToObject(j,"busy_edges",s.busyEdges);
  cJSON_AddNumberToObject(j,"clients",WiFi.softAPgetStationNum());
  cJSON_AddStringToObject(j,"station_ip",s.connected?WiFi.localIP().toString().c_str():"");
  char *raw=cJSON_PrintUnformatted(j);String result=raw?raw:"{}";cJSON_free(raw);cJSON_Delete(j);return result;
}
static bool parseWeather(const char *body, Weather &out) {
  cJSON *j=cJSON_Parse(body);if(!j)return false;
  cJSON *cur=cJSON_GetObjectItemCaseSensitive(j,"current");
  cJSON *t=cJSON_GetObjectItemCaseSensitive(cur,"temperature_2m");
  cJSON *h=cJSON_GetObjectItemCaseSensitive(cur,"relative_humidity_2m");
  cJSON *ts=cJSON_GetObjectItemCaseSensitive(cur,"time");
  const double now=double(time(nullptr));
  const bool good=cJSON_IsNumber(t)&&cJSON_IsNumber(h)&&cJSON_IsNumber(ts)&&
    isfinite(t->valuedouble)&&isfinite(h->valuedouble)&&isfinite(ts->valuedouble)&&
    t->valuedouble>=-90&&t->valuedouble<=70&&h->valuedouble>=0&&h->valuedouble<=100&&
    ts->valuedouble>=1704067200&&ts->valuedouble<=4102444800.0&&
    (!timeValid() || (ts->valuedouble<=now+900&&ts->valuedouble>=now-7200));
  if(good){out.temperature=t->valuedouble;out.humidity=h->valuedouble;out.timestamp=time_t(ts->valuedouble);out.fetched=time(nullptr);out.valid=true;}
  cJSON_Delete(j);return good;
}
static bool fetchWeather() {
  setStatus("FETCHING");
  NetworkClientSecure client;client.useBuiltinCACertBundle();client.setHandshakeTimeout(12);
  HTTPClient http;http.setConnectTimeout(8000);http.setTimeout(8000);http.useHTTP10(true);
  if(!http.begin(client,WeatherURL)){setStatus("WEATHER_ERROR","無法建立天氣服務連線");return false;}
  const int code=http.GET();
  if(code!=200||http.getSize()>4096){http.end();setStatus("WEATHER_ERROR","天氣服務暫時無法回應，稍後自動重試");Serial.printf("WEATHER HTTP error=%d\n",code);return false;}
  const String body=http.getString();http.end();Weather w;
  if(body.length()>4096||!parseWeather(body.c_str(),w)){setStatus("WEATHER_ERROR","天氣資料不完整或時間過舊，保留上次資料");return false;}
  {Guard g;const bool first=!state.weather.valid;state.weather=w;if(first)state.renderRequested=true;}
  setStatus("READY");Serial.printf("WEATHER OK city=JIAOXI temp=%.1f humidity=%.0f epoch=%lld\n",w.temperature,w.humidity,(long long)w.timestamp);return true;
}
static void drawWifiQR(esp_qrcode_handle_t qr) {
  const int size=esp_qrcode_get_size(qr),scale=min(4,164/(size+8));
  const int full=(size+8)*scale,x=(200-full)/2,y=27+(164-full)/2;
  // Four white modules on every side are the QR quiet zone.
  for(int row=0;row<size;++row)for(int col=0;col<size;++col)
    if(esp_qrcode_get_module(qr,col,row))canvas.rect(x+(col+4)*scale,y+(row+4)*scale,scale,scale,ClockCanvas::Black);
  Serial.printf("SETUP QR modules=%d scale=%d\n",size,scale);
}
static void drawSetup() {
  canvas.clear();canvas.centerText(1,"SCAN TO JOIN Wi-Fi");canvas.centerText(13,ApName);
  char payload[96];snprintf(payload,sizeof(payload),"WIFI:T:WPA;S:%s;P:%s;;",ApName,apPassword.c_str());
  esp_qrcode_config_t cfg=ESP_QRCODE_CONFIG_DEFAULT();cfg.display_func=drawWifiQR;cfg.max_qrcode_version=4;cfg.qrcode_ecc_level=ESP_QRCODE_ECC_LOW;
  if(esp_qrcode_generate(&cfg,payload)!=ESP_OK){
    canvas.clear();canvas.centerText(8,ApName,ClockCanvas::Black,2);canvas.centerText(40,"PASSWORD");
    char half[7];memcpy(half,apPassword.c_str(),6);half[6]=0;canvas.centerText(72,half,ClockCanvas::Black,3);
    memcpy(half,apPassword.c_str()+6,6);canvas.centerText(112,half,ClockCanvas::Black,3);
    canvas.centerText(154,"TYPE BOTH LINES, NO SPACE");
  }
  canvas.centerText(192,"192.168.4.1");
}
static void drawClock(const State &s) {
  char date[24]="WAITING FOR TIME",clock[8]="--:--",temp[12]="--.-",hum[8]="--",footer[32]="WAITING FOR WEATHER";
  if(timeValid()){stamp(time(nullptr),date,sizeof(date),"%Y-%m-%d %a");stamp(time(nullptr),clock,sizeof(clock),"%H:%M");}
  if(s.weather.valid){
    snprintf(temp,sizeof(temp),"%.1f",s.weather.temperature);snprintf(hum,sizeof(hum),"%.0f",s.weather.humidity);
    char wx[8];stamp(s.weather.timestamp,wx,sizeof(wx),"%H:%M");
    snprintf(footer,sizeof(footer),"WX %s / %s",wx,stale(s.weather)?"STALE":"5 MIN");
  }
  canvas.face(date,clock,temp,hum,"JIAOXI / YILAN",footer,s.connected,stale(s.weather));
}
static void refreshDisplay(bool showSetup) {
  State snapshot;{Guard g;state.busy=true;state.renderRequested=false;state.setupRequested=false;snapshot=state;}
  if(showSetup)drawSetup();else drawClock(snapshot);
  if(snapshot.rotation180)canvas.rotate180();
  const uint32_t start=millis();Serial.println("DISPLAY BEGIN");
  // Reassert the external module's pin directions on the display task.
  DEV_Module_Init();
  DEV_SPI_Begin();
  displayBusyLow=displayBusyEdges=0;previousBusy=-1;
  EPD_1IN54G_Init();
  const uint32_t refreshStart=millis(),lowBefore=displayBusyLow,edgesBefore=displayBusyEdges;
  if(EPD_1IN54G_Ok())EPD_1IN54G_Display(canvas.pixels);
  const bool signalsOK=displayBusyLow>lowBefore&&displayBusyEdges>edgesBefore&&millis()-refreshStart>=3000;
  const bool imageOK=EPD_1IN54G_Ok()&&signalsOK;if(EPD_1IN54G_Ok())EPD_1IN54G_Sleep();
  DEV_SPI_End();
  const bool ok=imageOK&&EPD_1IN54G_Ok();const uint32_t end=millis();
  {Guard g;state.busy=false;state.drawn=true;state.displayOK=ok;state.displayMs=end-start;state.displayFinishedMs=end;state.nextDisplay=end+RefreshMs;
    state.busyLowSamples=displayBusyLow;state.busyEdges=displayBusyEdges;
    if(ok){state.appliedRotation180=snapshot.rotation180;stamp(time(nullptr),state.lastDisplay,sizeof(state.lastDisplay));}
    else{strlcpy(state.status,"DISPLAY_ERROR",sizeof(state.status));strlcpy(state.error,"未讀到正常刷新訊號，請檢查電子紙電源與接線",sizeof(state.error));}
  }
  Serial.printf("DISPLAY %s duration_ms=%lu setup=%d rotation=%d busy_low=%lu edges=%lu\n",ok?"DONE":"FAIL",(unsigned long)(end-start),showSetup,snapshot.rotation180?180:0,(unsigned long)displayBusyLow,(unsigned long)displayBusyEdges);
}
static void worker(void *) {
  uint32_t revision=UINT32_MAX,lastConnect=0,nextFetch=0;bool wasConnected=false;
  for(;;){
    Settings cfg;State snapshot;{Guard g;cfg=settings;snapshot=state;}
    if(revision!=cfg.revision){
      revision=cfg.revision;WiFi.disconnect(false,false);wasConnected=false;nextFetch=0;
      if(cfg.ssid[0]){WiFi.begin(cfg.ssid,cfg.pass);lastConnect=millis();setStatus("CONNECTING");}
      else setStatus("SETUP");
    }
    bool connected=WiFi.status()==WL_CONNECTED;
    if(connected&&!wasConnected){configTzTime(TimeZone,"pool.ntp.org","time.google.com","time.cloudflare.com");nextFetch=0;Serial.println("WIFI CONNECTED");setStatus("WAIT_TIME");}
    if(!connected&&cfg.ssid[0]){
      if(wasConnected)setStatus("OFFLINE","Wi-Fi 連線中斷，會自動重試");
      if(millis()-lastConnect>=45000){WiFi.disconnect(false,false);WiFi.begin(cfg.ssid,cfg.pass);lastConnect=millis();setStatus("OFFLINE","尚未連上 Wi-Fi，請確認名稱與密碼");}
    }
    wasConnected=connected;{Guard g;state.connected=connected;}
    // Handle a physical orientation request ahead of scheduled HTTPS work.
    // A second press that returns to the applied direction cancels the flip.
    {Guard g;snapshot=state;}
    if(clock_refresh::rotationPending(snapshot.drawn,snapshot.rotation180,snapshot.appliedRotation180)){
      if(clock_refresh::waitMs(millis(),snapshot.displayFinishedMs,true,true)==0)
        refreshDisplay(!cfg.ssid[0]||snapshot.setupRequested);
      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }
    bool fetchRequested;{Guard g;fetchRequested=state.fetchRequested;if(connected&&timeValid())state.fetchRequested=false;}
    if(connected&&timeValid()&&(due(millis(),nextFetch)||fetchRequested)){
      const bool ok=fetchWeather();nextFetch=millis()+(ok?RefreshMs:60000);
    }
    {Guard g;snapshot=state;}
    const uint32_t now=millis();const bool allowed=clock_refresh::waitMs(now,snapshot.displayFinishedMs,snapshot.drawn,false)==0;
    // Preserve the existing paper image until a configured device has real
    // time/weather after boot; BOOT long press can still request setup.
    const bool firstReady=snapshot.drawn||!cfg.ssid[0]||snapshot.setupRequested||(timeValid()&&snapshot.weather.valid);
    if(allowed&&firstReady&&(snapshot.renderRequested||(cfg.ssid[0]&&due(now,snapshot.nextDisplay)))){
      refreshDisplay(!cfg.ssid[0]||snapshot.setupRequested);
    }
    vTaskDelay(pdMS_TO_TICKS(250));
  }
}
static void saveSettings() {
  if(!authorized())return;
  String ssid=server.arg("ssid"),pass=server.arg("pass");const bool open=server.arg("open")=="1";
  Settings cfg;{Guard g;cfg=settings;}
  if(ssid.isEmpty()||ssid.length()>32||pass.length()>63){sendText(400,"Wi-Fi 名稱需為 1–32 bytes，密碼最多 63 字元。");return;}
  if(open)pass="";
  else if(pass.isEmpty()&&ssid==cfg.ssid)pass=cfg.pass;
  if(!open&&(pass.length()<8||pass.length()>63)){sendText(400,"請輸入 8–63 字元的 Wi-Fi 密碼，或勾選無密碼網路。");return;}
  strlcpy(cfg.ssid,ssid.c_str(),sizeof(cfg.ssid));strlcpy(cfg.pass,pass.c_str(),sizeof(cfg.pass));
  cfg.revision++;
  // Store SSID and password together as one NVS blob, so interrupted saves
  // cannot pair a new network name with an old password.
  if(prefs.putBytes("wifi",&cfg,sizeof(cfg))!=sizeof(cfg)){
    sendText(500,"設定儲存失敗，請再試一次。");return;
  }
  const long long epoch=strtoll(server.arg("epoch").c_str(),nullptr,10);
  if(!timeValid()&&epoch>=1704067200&&epoch<=4102444800LL){timeval tv={time_t(epoch),0};settimeofday(&tv,nullptr);}
  {Guard g;settings=cfg;state.configured=true;state.fetchRequested=true;state.renderRequested=true;state.weather=Weather();}
  sendText(200,"已儲存，正在連線。電子紙會在允許的刷新時間到達後更新；可留在本頁查看狀態。");
  Serial.println("SETTINGS SAVED (credentials omitted)");
}
static void setupServer() {
  server.on("/",HTTP_GET,[]{String page=FPSTR(SetupPage);page.replace("%TOKEN%",token);server.sendHeader("Cache-Control","no-store");server.send(200,"text/html; charset=utf-8",page);});
  server.on("/status",HTTP_GET,[]{server.sendHeader("Cache-Control","no-store");server.send(200,"application/json; charset=utf-8",statusJSON());});
  server.on("/save",HTTP_POST,saveSettings);
  server.on("/refresh",HTTP_POST,[]{if(!authorized())return;{Guard g;state.fetchRequested=true;state.renderRequested=true;}sendText(202,"已排入更新，畫面仍會遵守至少 3 分鐘的刷新間隔。");});
  server.on("/scan",HTTP_GET,[]{
    if(!authorized())return;
    int n=WiFi.scanComplete();
    if(n==WIFI_SCAN_FAILED){WiFi.scanNetworks(true);sendText(202,"[]");return;}
    if(n==WIFI_SCAN_RUNNING){sendText(202,"[]");return;}
    cJSON *arr=cJSON_CreateArray();
    if(n>=0){for(int i=0;i<n&&i<24;++i){String name=WiFi.SSID(i);if(name.isEmpty())continue;cJSON *o=cJSON_CreateObject();cJSON_AddStringToObject(o,"ssid",name.c_str());cJSON_AddNumberToObject(o,"rssi",WiFi.RSSI(i));cJSON_AddItemToArray(arr,o);}}
    char *raw=cJSON_PrintUnformatted(arr);server.sendHeader("Cache-Control","no-store");server.send(200,"application/json; charset=utf-8",raw?raw:"[]");cJSON_free(raw);cJSON_Delete(arr);
  });
  server.onNotFound([]{sendText(404,"請開啟 http://192.168.4.1/");});server.begin();
}
static bool parserSelfTest() {
  Weather w;const bool bad1=!parseWeather("{}",w);
  const bool bad2=!parseWeather("{\"current\":{\"temperature_2m\":null,\"relative_humidity_2m\":50,\"time\":1790000000}}",w);
  const bool bad3=!parseWeather("{\"current\":{\"temperature_2m\":25,\"relative_humidity_2m\":101,\"time\":1790000000}}",w);
  char valid[160];snprintf(valid,sizeof(valid),"{\"current\":{\"temperature_2m\":-2.5,\"relative_humidity_2m\":0,\"time\":%lld}}",(long long)(timeValid()?time(nullptr):1790000000));
  const bool good=parseWeather(valid,w)&&w.temperature==-2.5&&w.humidity==0;
  return bad1&&bad2&&bad3&&good;
}
void setup() {
  Serial.begin(115200);delay(1000);mutex=xSemaphoreCreateMutex();
  if(!mutex){Serial.println("FATAL mutex allocation failed");return;}
  setenv("TZ",TimeZone,1);tzset();
  if(!prefs.begin("epclk",false)){Serial.println("FATAL settings unavailable");return;}
  state.rotation180=prefs.getBool("rot180",false);
  if(prefs.getBytesLength("wifi")==sizeof(settings))prefs.getBytes("wifi",&settings,sizeof(settings));
  settings.ssid[32]=0;settings.pass[64]=0;
  apPassword=prefs.getString("apkey","");if(apPassword.length()!=12){apPassword=randomKey();prefs.putString("apkey",apPassword);}
  token=randomKey()+randomKey();state.configured=settings.ssid[0]!=0;
  DEV_Module_Init();pinMode(9,INPUT_PULLUP);
  // On a fresh device show the provisioning card before starting the radio.
  // This also isolates panel startup from Wi-Fi initialization during bring-up.
  if(!state.configured)refreshDisplay(true);
  WiFi.persistent(false);WiFi.mode(WIFI_AP_STA);WiFi.setSleep(false);WiFi.setAutoReconnect(true);
  const bool apOK=WiFi.softAP(ApName,apPassword.c_str());setupServer();
  Serial.printf("XiaoWeatherClock 1.3 READY city=JIAOXI ap=%s ap_ok=%d parser_selftest=%d rotation=%d\n",ApName,apOK,parserSelfTest(),state.rotation180?180:0);
  Serial.println("Scan the setup QR to join Wi-Fi. Commands: STATUS SETUP SELFTEST APINFO (explicit local USB key recovery)");
  if(xTaskCreate(worker,"ClockWorker",12288,nullptr,1,nullptr)!=pdPASS)Serial.println("FATAL worker allocation failed");
}
void loop() {
  if(!mutex){delay(1000);return;}
  server.handleClient();
  static ButtonInput bootButton(2000);
  static bool armed=false;static uint32_t releasedAt=0;
  const bool pressed=digitalRead(9)==LOW;
  if(!armed){
    if(pressed)releasedAt=0;
    else if(!releasedAt)releasedAt=millis();
    else if(millis()-releasedAt>=100)armed=true;
  }else{
    const ButtonInput::Event event=bootButton.update(pressed,millis());
    if(event==ButtonInput::ShortPress){
      bool target;{Guard g;target=!state.rotation180;}
      const bool saved=prefs.putBool("rot180",target)>0&&prefs.getBool("rot180",!target)==target;
      if(saved){Guard g;state.rotation180=target;}
      Serial.printf("BUTTON rotation=%d saved=%d refresh=priority\n",target?180:0,saved);
    }else if(event==ButtonInput::LongPress){
      Guard g;state.setupRequested=true;state.renderRequested=true;Serial.println("BUTTON setup requested");
    }
  }
  while(Serial.available()){
    char c=Serial.read();if(c=='\n'){
      serialInput.trim();
      if(serialInput=="STATUS")Serial.println(statusJSON());
      else if(serialInput=="APINFO"){
        // Local physical USB recovery only. No web endpoint exposes this key.
        Serial.printf("APINFO {\"ssid\":\"%s\",\"password\":\"%s\"}\n",ApName,apPassword.c_str());
      }
      else if(serialInput=="SELFTEST")Serial.printf("PARSER SELFTEST %s\n",parserSelfTest()?"PASS":"FAIL");
      else if(serialInput=="SETUP"){Guard g;state.setupRequested=true;state.renderRequested=true;}
      serialInput="";
    }else if(c!='\r'&&serialInput.length()<64)serialInput+=c;
  }
  delay(3);
}
