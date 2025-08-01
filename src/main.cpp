// Workaround for HTTP method conflicts
#define HTTP_METHOD_MAP(XX) \
  XX(0,  DELETE,      DELETE)       \
  XX(1,  GET,         GET)          \
  XX(2,  HEAD,        HEAD)         \
  XX(3,  POST,        POST)         \
  XX(4,  PUT,         PUT)          \
  XX(5,  CONNECT,     CONNECT)      \
  XX(6,  OPTIONS,     OPTIONS)      \
  XX(7,  TRACE,       TRACE)        \
  XX(8,  COPY,        COPY)         \
  XX(9,  LOCK,        LOCK)         \
  XX(10, MKCOL,       MKCOL)        \
  XX(11, MOVE,        MOVE)         \
  XX(12, PROPFIND,    PROPFIND)     \
  XX(13, PROPPATCH,   PROPPATCH)    \
  XX(14, SEARCH,      SEARCH)       \
  XX(15, UNLOCK,      UNLOCK)       \
  XX(16, BIND,        BIND)         \
  XX(17, REBIND,      REBIND)       \
  XX(18, UNBIND,      UNBIND)       \
  XX(19, ACL,         ACL)          \
  XX(20, REPORT,      REPORT)       \
  XX(21, MKACTIVITY,  MKACTIVITY)   \
  XX(22, CHECKOUT,    CHECKOUT)     \
  XX(23, MERGE,       MERGE)        \
  XX(24, MSEARCH,     MSEARCH)      \
  XX(25, NOTIFY,      NOTIFY)       \
  XX(26, SUBSCRIBE,   SUBSCRIBE)    \
  XX(27, UNSUBSCRIBE, UNSUBSCRIBE)  \
  XX(28, PATCH,       PATCH)        \
  XX(29, PURGE,       PURGE)        \
  XX(30, MKCALENDAR,  MKCALENDAR)   \
  XX(31, LINK,        LINK)         \
  XX(32, UNLINK,      UNLINK)       \
  XX(33, SOURCE,      SOURCE)       \
  XX(34, PRI,         PRI)          \
  XX(35, DESCRIBE,    DESCRIBE)     \
  XX(36, ANNOUNCE,    ANNOUNCE)     \
  XX(37, SETUP,       SETUP)        \
  XX(38, PLAY,        PLAY)         \
  XX(39, PAUSE,       PAUSE)        \
  XX(40, TEARDOWN,    TEARDOWN)     \
  XX(41, GET_PARAMETER, GET_PARAMETER) \
  XX(42, SET_PARAMETER, SET_PARAMETER) \
  XX(43, REDIRECT,    REDIRECT)     \
  XX(44, RECORD,      RECORD)       \
  XX(45, FLUSH,       FLUSH)

#include <WiFi.h>
#include <AsyncTCP.h>
#include <AsyncEventSource.h>
#include <wifimanager.h>
#include <Preferences.h>
#include <TimeLib.h>
#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include "time.h"


const char *TZ_INFO = "PST8PDT,M3.2.0,M11.1.0";  // Example: Pacific Time (USA)

// Function prototypes
void startMotor();
void stopMotor();
void startSound();
void stopSound();
void saveConfig();
void checkSchedule();
void calculateFeedSchedule();
void logEvent(const String& message);
String getTimeString(time_t t);
String getScheduleString();
void debugPrintSchedule();
void initTime();
void printCurrentTime();


// Motor and sound control pins
const int motor_IN1 = 12;
const int motor_IN2 = 14;
const int speaker_IN3 = 27;
const int speaker_IN4 = 26;
const int speaker_ENB = 25;
const int buttonPin = 4;

// Variables
bool motorRunning = false;
bool soundPlaying = false;
bool systemEnabled = true;
time_t motorStartTime = 0;
time_t soundStartTime = 0;
unsigned long lastButtonPress = 0;
const unsigned long debounceDelay = 200;
unsigned long runDuration = 5000;  // Default run duration in ms

// Feeding schedule
struct FeedEvent {
  time_t triggerTime;
  unsigned long soundDuration;
  unsigned long motorDuration;
  bool completed;
};

#define MAX_EVENTS 20
FeedEvent feedSchedule[MAX_EVENTS];
int currentEvent = -1;
time_t doorOpenTime;
time_t doorCloseTime;
unsigned long totalFeedSeconds = 100;    // Z
unsigned long smallFeedSeconds = 5;      // Y
unsigned long numSmallFeedings = 10;     // X
unsigned long soundBeforeMotor = 3;      // seconds
unsigned long minutesBeforeDoor = 11;    // calculated from X

// Persistent settings
Preferences preferences;

// WiFi and server
WIFIMANAGER WifiManager;
AsyncWebServer webServer(80);

// HTML page
const char index_html[] = R"rawliteral(
<!DOCTYPE HTML>
<html>
<head>
  <title>Duck Feeding System</title>
  <meta name="viewport" content="width=device-width, initial-scale=1">
</head>
<body>
  <h1>Duck Feeding System</h1>
  
  <div>
    <h2>Current Time: <span id="currentTime">%CURRENTTIME%</span></h2>
    <div>
  <h2>Time Information</h2>
  <div>
    Current Time: <span id="currentTime">%CURRENTTIME%</span><br>
    DST Active: <span id="dstStatus">%DSTSTATUS%</span>
  </div>
</div>
    <div>
      System Status: <span id="systemStatus">%SYSTEMSTATUS%</span><br>
      Motor Status: <span id="motorStatus">%MOTORSTATUS%</span><br>
      Sound Status: <span id="soundStatus">%SOUNDSTATUS%</span>
    </div>
  </div>
  
  <div>
    <h2>Schedule Settings</h2>
    <div>
      <label>Door Opening Time:</label>
      <input type="time" id="doorOpenTime" value="%DOOROPENTIME%">
    </div>
    <div>
      <label>Door Closing Time:</label>
      <input type="time" id="doorCloseTime" value="%DOORCLOSETIME%">
    </div>
    <div>
      <label>Total Feeding Seconds (Z):</label>
      <input type="number" id="totalFeedSeconds" value="%TOTALFEEDSECONDS%">
    </div>
    <div>
      <label>Small Feeding Seconds (Y):</label>
      <input type="number" id="smallFeedSeconds" value="%SMALLFEEDSECONDS%">
    </div>
    <div>
      <label>Number of Small Feedings (X):</label>
      <input type="number" id="numSmallFeedings" value="%NUMSMALLFEEDINGS%">
    </div>
    <div>
      <label>Sound Before Motor (seconds):</label>
      <input type="number" id="soundBeforeMotor" value="%SOUNDBEFOREMOTOR%">
    </div>
    <button onclick="saveSettings()">Save Settings</button>
    <button onclick="calculateSchedule()">Calculate Schedule</button>
    <button onclick="manualFeed()">Manual Feed Now</button>
  </div>
  
  <div>
    <h2>Feeding Schedule</h2>
    <pre id="scheduleDisplay">%SCHEDULE%</pre>
  </div>
  
  <div>
    <h2>System Control</h2>
    <button onclick="toggleSystem()" id="systemToggleBtn">%SYSTEMTOGGLE%</button>
    <button onclick="resetWifi()">Reset WiFi</button>
  </div>

  <script>
    function updateCurrentTime() {
      fetch('/currenttime')
        .then(response => response.text())
        .then(time => {
          document.getElementById('currentTime').textContent = time;
        });
    }
    
    function saveSettings() {
  // Create FormData object instead of JSON
  const formData = new FormData();
  formData.append('doorOpenTime', document.getElementById('doorOpenTime').value);
  formData.append('doorCloseTime', document.getElementById('doorCloseTime').value);
  formData.append('totalFeedSeconds', document.getElementById('totalFeedSeconds').value);
  formData.append('smallFeedSeconds', document.getElementById('smallFeedSeconds').value);
  formData.append('numSmallFeedings', document.getElementById('numSmallFeedings').value);
  formData.append('soundBeforeMotor', document.getElementById('soundBeforeMotor').value);

  fetch('/savesettings', {
    method: 'POST',
    body: formData // Note: Don't set Content-Type header - the browser will do it automatically
  })
  .then(response => response.text())
  .then(data => {
    alert(data);
    calculateSchedule();
  })
  .catch(error => {
    alert("Error saving settings: " + error);
  });
}  
    
    function calculateSchedule() {
      fetch('/calculateschedule')
        .then(response => response.text())
        .then(schedule => {
          document.getElementById('scheduleDisplay').textContent = schedule;
        });
    }
    
    function manualFeed() {
      if(confirm('Run motor for 5 seconds now?')) {
        fetch('/manualfeed?seconds=5')
          .then(response => response.text())
          .then(data => alert(data));
      }
    }
    
    function toggleSystem() {
      fetch('/togglesystem')
        .then(response => response.text())
        .then(data => {
          document.getElementById('systemStatus').textContent = 
            data === 'on' ? 'ENABLED' : 'DISABLED';
          document.getElementById('systemToggleBtn').textContent = 
            data === 'on' ? 'Disable System' : 'Enable System';
        });
    }
    
    function resetWifi() {
      if(confirm('Reset WiFi settings and restart?')) {
        fetch('/resetwifi')
          .then(response => alert('WiFi settings reset. Device will restart.'));
      }
    }
    
    setInterval(updateCurrentTime, 1000);
    updateCurrentTime();
    calculateSchedule();
  </script>
</body>
</html>
)rawliteral";


String logData;

void printCurrentTime() {
  time_t now;
  time(&now);
  struct tm *tm = localtime(&now);
  Serial.printf("Time: %s, DST: %s\n", 
               getTimeString(now).c_str(),
               tm->tm_isdst ? "ON" : "OFF");
}

void initTime() {
  configTime(0, 0, "pool.ntp.org");  // Connect to NTP (UTC)
  setenv("TZ", TZ_INFO, 1);          // Set timezone
  tzset();

    // Verify time sync
  time_t now = time(nullptr);
  while(now < 100000) { // Wait for valid time
    delay(100);
    now = time(nullptr);
  }
}

String processor(const String& var) {
  time_t now;
  time(&now);

  if(var == "CURRENTTIME") return getTimeString(now);
    else if(var == "DSTSTATUS") {
    struct tm *tm = localtime(&now);
    return tm->tm_isdst > 0 ? "Yes (DST Active)" : "No";  }
  else if(var == "SYSTEMSTATUS") return systemEnabled ? "ENABLED" : "DISABLED";
  else if(var == "MOTORSTATUS") return motorRunning ? "RUNNING" : "STOPPED";
  else if(var == "SOUNDSTATUS") return soundPlaying ? "PLAYING" : "STOPPED";
  else if(var == "DOOROPENTIME") {
    char buf[6];
    sprintf(buf, "%02d:%02d", hour(doorOpenTime), minute(doorOpenTime));
    return String(buf);
  }
  else if(var == "DOORCLOSETIME") {
    char buf[6];
    sprintf(buf, "%02d:%02d", hour(doorCloseTime), minute(doorCloseTime));
    return String(buf);
  }
  else if(var == "TOTALFEEDSECONDS") return String(totalFeedSeconds);
  else if(var == "SMALLFEEDSECONDS") return String(smallFeedSeconds);
  else if(var == "NUMSMALLFEEDINGS") return String(numSmallFeedings);
  else if(var == "SOUNDBEFOREMOTOR") return String(soundBeforeMotor);
  else if(var == "SCHEDULE") return getScheduleString();
  else if(var == "SYSTEMTOGGLE") return systemEnabled ? "Disable System" : "Enable System";
  return String();
}

void logEvent(const String& message) {
  time_t now;
  time(&now); // Get current time using standard time functions
  
  String timestamp = "[" + getTimeString(now) + "] ";
  logData = timestamp + message + "\n" + logData;
  
  if (logData.length() > 2000) {
    logData = logData.substring(0, 2000);
  }
  Serial.println(message);
}

String getTimeString(time_t t) {
  struct tm *tm = localtime(&t); // Auto-adjusts for TZ/DST
  char buf[20];
  strftime(buf, sizeof(buf), "%H:%M:%S", tm);
  return String(buf);
}

String getScheduleString() {
  String result = "Next Events:\n";
  time_t now;
  time(&now); // Gets current time (auto-adjusted for TZ/DST)  

  for (int i = 0; i < MAX_EVENTS; i++) {
    if (feedSchedule[i].triggerTime == 0) continue;
    
    result += getTimeString(feedSchedule[i].triggerTime) + " - ";
    result += "Sound: " + String(feedSchedule[i].soundDuration) + "s, ";
    result += "Motor: " + String(feedSchedule[i].motorDuration) + "s";
    result += feedSchedule[i].completed ? " (completed)" : "";
    result += "\n";
  }
  
  if (currentEvent >= 0 && currentEvent < MAX_EVENTS) {
    result += "\nCurrent Event: " + String(currentEvent) + "\n";
  }
  
  return result;
}

void calculateFeedSchedule() {
  // Clear existing schedule
  memset(feedSchedule, 0, sizeof(feedSchedule));

  // Get today's date at midnight (UTC)
  time_t now;
  time(&now); // Gets current time (auto-adjusted for TZ/DST)
  time_t midnight = now - (now % 86400); // Rounds down to midnight

  // Convert door times from "time-of-day" to full timestamps (today + time)
  time_t morningStart = midnight + doorOpenTime - (minutesBeforeDoor * 60);
  time_t eveningStart = midnight + doorCloseTime - (minutesBeforeDoor * 60);

  unsigned long remainingSeconds = totalFeedSeconds;
  
  // Create morning feed events
  for (int i = 0; i < numSmallFeedings && remainingSeconds > 0; i++) {
    feedSchedule[i].triggerTime = morningStart + (i * 60); // One minute apart
    feedSchedule[i].soundDuration = soundBeforeMotor;
    
    if (i == numSmallFeedings - 1) {
      feedSchedule[i].motorDuration = remainingSeconds;
      remainingSeconds = 0;
    } else {
      feedSchedule[i].motorDuration = smallFeedSeconds;
      remainingSeconds -= smallFeedSeconds;
    }
  }
  
  // Create evening feed events
  remainingSeconds = totalFeedSeconds;
  for (int i = numSmallFeedings; i < numSmallFeedings*2 && remainingSeconds > 0; i++) {
    feedSchedule[i].triggerTime = eveningStart + ((i-numSmallFeedings) * 60);
    feedSchedule[i].soundDuration = soundBeforeMotor;
    
    if (i == numSmallFeedings*2 - 1) {
      feedSchedule[i].motorDuration = remainingSeconds;
      remainingSeconds = 0;
    } else {
      feedSchedule[i].motorDuration = smallFeedSeconds;
      remainingSeconds -= smallFeedSeconds;
    }
  }

  // DEBUG: Print the calculated schedule
  Serial.println("\n--- Calculated Schedule ---");
  for (int i = 0; i < MAX_EVENTS; i++) {
    if (feedSchedule[i].triggerTime != 0) {
      Serial.printf(
        "Event %02d: Time=%s | Sound=%ds | Motor=%ds\n",
        i,
        getTimeString(feedSchedule[i].triggerTime).c_str(),
        feedSchedule[i].soundDuration,
        feedSchedule[i].motorDuration
      );
    }
  }
  
  logEvent("Calculated new feeding schedule");
}

void debugPrintSchedule() {
  for (int i = 0; i < MAX_EVENTS; i++) {
    if (feedSchedule[i].triggerTime == 0) continue;
    Serial.printf("Event %d: Time=%s, Sound=%lus, Motor=%lus, Completed=%d\n",
                 i,
                 getTimeString(feedSchedule[i].triggerTime).c_str(),
                 feedSchedule[i].soundDuration,
                 feedSchedule[i].motorDuration,
                 feedSchedule[i].completed);
  }
}

void checkSchedule() {
  time_t now;
  time(&now); // Gets current time (auto-adjusted for TZ/DST)
  
  // logEvent("Current Event #" + String(currentEvent));
  // Check if we should start a new event
  if (currentEvent == -1) {
    for (int i = 0; i < MAX_EVENTS; i++) {
      if (feedSchedule[i].triggerTime != 0 && 
          !feedSchedule[i].completed && 
          now >= feedSchedule[i].triggerTime) {
        currentEvent = i;
        feedSchedule[i].completed = true;
        startSound();
        soundStartTime = now;
        logEvent("Starting event " + String(i) + " - Sound first");
        break;
      }
    }
  }
  
  // Handle current event
  if (currentEvent >= 0 && currentEvent < MAX_EVENTS) {
    FeedEvent &event = feedSchedule[currentEvent];
    
    // If sound is playing and time to start motor
    if (soundPlaying && now - soundStartTime >= event.soundDuration) {
      stopSound();
      startMotor();
      motorStartTime = now;
      logEvent("Starting motor for event " + String(currentEvent));
    }
    
    // If motor is running and time to stop
    if (motorRunning && now - motorStartTime >= event.motorDuration) {
      time_t now;
      time(&now);
      stopMotor();
      currentEvent = -1;
      logEvent("Completed event " + String(currentEvent));
    }
  }
}

void startMotor() {
  digitalWrite(motor_IN1, HIGH);
  digitalWrite(motor_IN2, LOW);
  motorRunning = true;
  time(&motorStartTime); // Now uses correct type
}

void stopMotor() {
  digitalWrite(motor_IN1, LOW);
  digitalWrite(motor_IN2, LOW);
  motorRunning = false;
}

void startSound() {
  digitalWrite(speaker_IN3, HIGH);
  digitalWrite(speaker_IN4, LOW);
  analogWrite(speaker_ENB, 128);
  soundPlaying = true;
  time(&soundStartTime); // Now uses correct type
}

void stopSound() {
  digitalWrite(speaker_IN3, LOW);
  digitalWrite(speaker_IN4, LOW);
  analogWrite(speaker_ENB, 0);
  soundPlaying = false;
}

bool validateTimeSettings() {
  // 86400 seconds = 24 hours (60 sec * 60 min * 24 hrs)
  const long secondsInDay = 86400;
  
  // Check door opening time
  if(doorOpenTime >= secondsInDay) {
    Serial.println("Invalid doorOpenTime - value too large");
    Serial.printf("Current value: %ld seconds (%ld hours)\n", 
                 doorOpenTime, doorOpenTime/3600);
    Serial.println("Resetting to default 7:00 AM (25200 seconds)");
    
    doorOpenTime = 7 * 3600; // 7 AM in seconds
    return false; // Indicates we had to correct something
  }
  
  // Check door closing time
  if(doorCloseTime >= secondsInDay) {
    Serial.println("Invalid doorCloseTime - value too large");
    Serial.printf("Current value: %ld seconds (%ld hours)\n", 
                 doorCloseTime, doorCloseTime/3600);
    Serial.println("Resetting to default 6:00 PM (64800 seconds)");
    
    doorCloseTime = 18 * 3600; // 6 PM in seconds
    return false; // Indicates we had to correct something
  }
  
  return true; // Everything was valid
}

void saveConfig() {
  preferences.putULong("doorOpen", doorOpenTime);
  preferences.putULong("doorClose", doorCloseTime);
  preferences.putULong("totalSec", totalFeedSeconds);
  preferences.putULong("smallSec", smallFeedSeconds);
  preferences.putULong("numSmall", numSmallFeedings);
  preferences.putULong("soundBefore", soundBeforeMotor);
  preferences.putBool("enabled", systemEnabled);

  preferences.putULong("doorOpen", 7 * 3600); // 7 AM = 25,200 seconds
  preferences.putULong("doorClose", 18 * 3600); // 6 PM = 64,800 seconds  

  logEvent("Settings saved to flash");
}


void printTimeDebug(const char* context) {
  time_t now;
  time(&now);  // Get current time
  struct tm *timeinfo = localtime(&now);
  
  Serial.printf("\n[%s] Time Debug:\n", context);
  
  // Current system time (auto-adjusted for TZ/DST)
  Serial.printf("System Time: %s", asctime(timeinfo)); // Includes newline
  Serial.printf("Unix Timestamp: %ld\n", now);
  
  // Timezone info
  Serial.printf("Timezone: %s\n", TZ_INFO);
  Serial.printf("Is DST: %s\n", timeinfo->tm_isdst ? "Yes" : "No");
  
  // Door times (still in seconds-since-midnight format)
  char doorOpenStr[9];
  sprintf(doorOpenStr, "%02d:%02d:%02d", 
          (int)(doorOpenTime/3600), 
          (int)((doorOpenTime%3600)/60), 
          (int)(doorOpenTime%60));
          
  char doorCloseStr[9];
  sprintf(doorCloseStr, "%02d:%02d:%02d",
          (int)(doorCloseTime/3600),
          (int)((doorCloseTime%3600)/60),
          (int)(doorCloseTime%60));
          
  Serial.printf("Door Open: %s\n", doorOpenStr);
  Serial.printf("Door Close: %s\n", doorCloseStr);
}


void setup() {
  Serial.begin(115200);
  
  // Initialize hardware
  pinMode(motor_IN1, OUTPUT);
  pinMode(motor_IN2, OUTPUT);
  pinMode(speaker_IN3, OUTPUT);
  pinMode(speaker_IN4, OUTPUT);
  pinMode(speaker_ENB, OUTPUT);
  pinMode(buttonPin, INPUT_PULLUP);
  
  // Initialize preferences and load settings
  preferences.begin("duck-feeder", false);
  doorOpenTime = preferences.getULong("doorOpen", 7 * 3600);
  doorCloseTime = preferences.getULong("doorClose", 18 * 3600);
  totalFeedSeconds = preferences.getULong("totalSec", 100);
  smallFeedSeconds = preferences.getULong("smallSec", 5);
  numSmallFeedings = preferences.getULong("numSmall", 10);
  soundBeforeMotor = preferences.getULong("soundBefore", 3);
  systemEnabled = preferences.getBool("enabled", true);
  minutesBeforeDoor = numSmallFeedings + 1;
  
  calculateFeedSchedule();
  
  // Initialize WiFi
  WiFi.mode(WIFI_STA);
  
  // Initialize WiFiManager
  WifiManager.startBackgroundTask();
  WifiManager.fallbackToSoftAp(true);
  WifiManager.attachWebServer(&webServer);
  WifiManager.attachUI();

  
  // Web server routes
  webServer.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
    request->send_P(200, "text/html", index_html, processor);
  });

  webServer.on("/currenttime", HTTP_GET, [](AsyncWebServerRequest *request){
    time_t now;
    time(&now); // Get current time (auto-adjusted for TZ/DST)
    request->send(200, "text/plain", getTimeString(now));
  });

  webServer.on("/savesettings", HTTP_POST, [](AsyncWebServerRequest *request){
    time_t beforeTime;
    time(&beforeTime); // Get timestamp before changes

    // Check if we have any parameters at all
    if(request->params() > 0) {
      // Check if we have form data (traditional POST)
      if(request->hasParam("doorOpenTime", true)) {
        // Handle as form data
        doorOpenTime = (request->getParam("doorOpenTime", true)->value().substring(0,2).toInt() * 3600) + 
                      (request->getParam("doorOpenTime", true)->value().substring(3,5).toInt() * 60);
        doorCloseTime = (request->getParam("doorCloseTime", true)->value().substring(0,2).toInt() * 3600) + 
                      (request->getParam("doorCloseTime", true)->value().substring(3,5).toInt() * 60);
        
        totalFeedSeconds = request->getParam("totalFeedSeconds", true)->value().toInt();
        smallFeedSeconds = request->getParam("smallFeedSeconds", true)->value().toInt();
        numSmallFeedings = request->getParam("numSmallFeedings", true)->value().toInt();
        soundBeforeMotor = request->getParam("soundBeforeMotor", true)->value().toInt();
        
        minutesBeforeDoor = numSmallFeedings + 1;
        
        calculateFeedSchedule();
        saveConfig();
        
        printTimeDebug("After settings save");
        
        // Calculate time difference using POSIX time
        time_t afterTime;
        time(&afterTime);
        Serial.printf("Time changed by: %d seconds\n", afterTime - beforeTime);

        request->send(200, "text/plain", "Settings saved and schedule updated");
        return;
      }
    }
    
    // If we got here, either no params or not form data - try JSON
    if(request->_tempObject != nullptr) {
      String body = String((char*)request->_tempObject);
      DynamicJsonDocument doc(512);
      DeserializationError error = deserializeJson(doc, body);
      
      if(!error) {
        String openTimeStr = doc["doorOpenTime"].as<String>();
        String closeTimeStr = doc["doorCloseTime"].as<String>();
        
        doorOpenTime = (openTimeStr.substring(0,2).toInt() * 3600) + 
                      (openTimeStr.substring(3,5).toInt() * 60);
        doorCloseTime = (closeTimeStr.substring(0,2).toInt() * 3600) + 
                      (closeTimeStr.substring(3,5).toInt() * 60);
        
        totalFeedSeconds = doc["totalFeedSeconds"];
        smallFeedSeconds = doc["smallFeedSeconds"];
        numSmallFeedings = doc["numSmallFeedings"];
        soundBeforeMotor = doc["soundBeforeMotor"];
        
        minutesBeforeDoor = numSmallFeedings + 1;
        
        calculateFeedSchedule();
        saveConfig();
        
        // Calculate time difference using POSIX time
        time_t afterTime;
        time(&afterTime);
        Serial.printf("Time changed by: %d seconds\n", afterTime - beforeTime);
        
        request->send(200, "text/plain", "Settings saved and schedule updated");
        return;
      }
    }
    
    request->send(400, "text/plain", "No valid data received");
  });

  webServer.on("/calculateschedule", HTTP_GET, [](AsyncWebServerRequest *request){
    calculateFeedSchedule();
    request->send(200, "text/plain", getScheduleString());
  });
  
  webServer.on("/manualfeed", HTTP_GET, [](AsyncWebServerRequest *request){
    if (request->hasParam("seconds")) {
      unsigned long seconds = request->getParam("seconds")->value().toInt();
      startMotor();
      time(&motorStartTime); // Get current time
      motorStartTime -= (runDuration - seconds); // Adjust for duration
      request->send(200, "text/plain", "Manual feed started for " + String(seconds) + " seconds");
    }
  });
  
  webServer.on("/togglesystem", HTTP_GET, [](AsyncWebServerRequest *request){
    systemEnabled = !systemEnabled;
    saveConfig();
    request->send(200, "text/plain", systemEnabled ? "on" : "off");
  });
  
  webServer.on("/resetwifi", HTTP_GET, [](AsyncWebServerRequest *request){
    WiFi.disconnect(true);
    request->send(200, "text/plain", "WiFi settings cleared. Restarting...");
    delay(1000);
    ESP.restart();
  });


  // Sync time every hour (only when WiFi is connected)
  static unsigned long lastNTPSync = 0;
  if (millis() - lastNTPSync > 3600000 && WiFi.status() == WL_CONNECTED) {
      Serial.println("Attempting NTP time sync...");
      configTime(0, 0, "pool.ntp.org");  // Re-initialize NTP
      setenv("TZ", TZ_INFO, 1);          // Reapply timezone
      tzset();
      
      // Verify sync succeeded
      time_t now;
      if(time(&now) && now > 100000) {  // Valid time is after 1970
          Serial.printf("Time synchronized: %s", asctime(localtime(&now)));
          lastNTPSync = millis();
      } else {
          Serial.println("NTP sync failed");
          lastNTPSync = millis() - 3300000;  // Retry in 5 minutes
      }
  }

    // Start web server
    webServer.begin();
    logEvent("HTTP server started");

    if(WiFi.status() == WL_CONNECTED) {

      if (MDNS.begin("duckfeeder")) { // Name your device
        Serial.println("mDNS started: http://duckfeeder.local");
      }
          initTime(); // Initialize timezone-aware NTP
  } else {
    Serial.println("WiFi not connected - can't sync time");
  }
}


void loop() {
  static unsigned long lastPrint = 0;
  if(millis() - lastPrint > 10000) {
    printCurrentTime();
    lastPrint = millis();
  }

  static time_t lastDSTCheck = 0;
  time_t now;
  time(&now); // Gets current time (auto-adjusted for TZ/DST)
  
  debugPrintSchedule();
  // Rest of your existing loop() code...
  delay(10000); // Optional: Add delay to avoid spamming Serial Monitor  

  static unsigned long lastTimeSync = 0;
  if (millis() - lastTimeSync > 3600000 && WiFi.status() == WL_CONNECTED) { // Every hour
    Serial.println("Syncing time with NTP...");
    
    // 1. Initialize NTP client
    configTime(0, 0, "pool.ntp.org");  // 0 offset because we handle TZ separately
    setenv("TZ", TZ_INFO, 1);          // Apply timezone rules
    tzset();
    
    // 2. Verify sync succeeded
    time_t now;
    if(time(&now) && now > 100000) {  // Valid if > Jan 1 1970
        Serial.printf("Time synced: %s", asctime(localtime(&now)));
        lastTimeSync = millis();
    } else {
        Serial.println("Sync failed - retrying in 5 minutes");
        lastTimeSync = millis() - 3300000; // Retry in 5 minutes
    }
  }

  // Handle motor timeout
  if (motorRunning) {
    time_t now;
    time(&now);
    if (now - motorStartTime >= runDuration) {
        stopMotor();
        currentEvent = -1;
    }
  } // <-- This closing brace was missing for the motorRunning block
  
  // Handle sound timeout
  if (soundPlaying) {
    time_t now;
    time(&now); // Get current time
    
    if (now - soundStartTime >= feedSchedule[currentEvent].soundDuration) {
        stopSound();
        startMotor();
        motorStartTime = now; // Use the same timestamp we just got
    }
  }
  
  // Handle button press
  if (digitalRead(buttonPin) == LOW && millis() - lastButtonPress > debounceDelay) {
    lastButtonPress = millis();
    if (motorRunning) stopMotor(); else startMotor();
    delay(100);
  }
  
  // Check schedule if system is enabled
  if (systemEnabled) {
    checkSchedule();
  }
  
  delay(100);
}
