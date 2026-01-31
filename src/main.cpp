#include <WiFi.h>
#include <AsyncTCP.h>
#include <AsyncEventSource.h>
// #include <wifimanager.h>
#include <Preferences.h>
#include <TimeLib.h>
#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include "time.h"
#include <driver/dac.h>
#include <ElegantOTA.h>
#include <vector>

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
void syncTimeDaily();
void sendEvent(String event, String data);


// Motor and sound control pins
const int motor_IN1 = 12;
const int motor_IN2 = 14;

const int SPEAKER_PIN = 25;       // GPIO that drives the speaker
const int SPEAKER_CH  = 0;        // ledc channel 0

const int buttonPin = 4;

// Variables
bool motorRunning = false;
bool soundPlaying = false;
bool systemEnabled = true;
time_t motorStartTime = 0;
time_t soundStartTime = 0;
unsigned long lastButtonPress = 0;
const unsigned long debounceDelay = 200;
unsigned long runDuration = 5;  // seconds
time_t lastNTPSyncTime = 0;
const time_t SYNC_INTERVAL = 86400; // 24 hours in seconds
bool paused = false; 
static bool built = false;


// Feeding schedule
struct FeedEvent {
  time_t triggerTime;
  unsigned long soundDuration;
  unsigned long motorDuration;
  bool completed;
};



int currentEvent = -1;
time_t doorOpenTime;
time_t doorCloseTime;
unsigned long totalFeedSeconds = 100;    // Z
unsigned long smallFeedSeconds = 5;      // Y
unsigned long numSmallFeedings = 10;     // X

std::vector<FeedEvent> feedSchedule;

unsigned long soundBeforeMotor = 3;      // seconds
unsigned long minutesBeforeDoor = 11;    // calculated from X

// Persistent settings
Preferences preferences;

//WIFI CREDENTIALS
const char* WIFI_SSID     = "Otterhousehold";
const char* WIFI_PASSWORD = "turquoise33";

// Create an event source object (global)
AsyncEventSource events("/events");

// WiFi and server
// WIFIMANAGER WifiManager;
AsyncWebServer webServer(80);

// HTML page
const char index_html[] = R"rawliteral(
<!DOCTYPE HTML>
<html>
<head>
  <title>Duck Feeding System</title>
  <meta name="viewport" content="width=device-width, initial-scale=1">


  <!-- Milligram CSS (12 kB) -->
<link rel="stylesheet"
      href="https://fonts.googleapis.com/css?family=Roboto:300,300italic,700,700italic">
<link rel="stylesheet"
      href="https://cdnjs.cloudflare.com/ajax/libs/normalize/8.0.1/normalize.min.css">
<link rel="stylesheet"
      href="https://cdnjs.cloudflare.com/ajax/libs/milligram/1.4.1/milligram.min.css">



  </head>





<body>
  <h1>Duck Feeding System</h1>
  
  <div id="statusBanner" style=">
  System Status: IDLE
</div>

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
      <label>Total Feeding Seconds Per Feeding(Z):</label>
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
    </div>
    <div>
     <h2>Manual Sound</h2>
      <button onclick="manualSound()">Play Sound Now</button>
    </div>
    <div>
      <h2>Manual Feed</h2>
      <label>Duration (seconds): </label>
      <input type="number" id="manualFeedDuration" value="5" min="1" max="60">
      <button onclick="manualFeed()">Run Motor</button>
    </div>
  
  <div>
    <h2>Feeding Schedule</h2>
    <pre id="scheduleDisplay">%SCHEDULE%</pre>
  </div>
  
  <div>
    <h2>System Control</h2>
    <button id="pauseBtn" onclick="togglePause()">Pause/Resume</button>
    <button onclick="resetWifi()">Reset Wi-Fi</button>
  </div>

<script>
    // Global variables
    let motorRunning = false;
    let soundPlaying = false;
    let runDuration = 5;

    // Initialize EventSource
    const eventSource = new EventSource("/events");
    eventSource.addEventListener("motor_state", (e) => {
      motorRunning = (e.data === "on");
      updateStatusBanner();
    });
    eventSource.addEventListener("sound_state", (e) => {
      soundPlaying = (e.data === "on");
      updateStatusBanner();
    });

    function updateCurrentTime() {
      fetch('/currenttime')
        .then(response => response.text())
        .then(time => {
          document.getElementById('currentTime').textContent = time;
        });
    }
    
    // Save Settings Function
    function saveSettings() {
      const formData = new FormData();
      formData.append('doorOpenTime', document.getElementById('doorOpenTime').value);
      formData.append('doorCloseTime', document.getElementById('doorCloseTime').value);
      formData.append('totalFeedSeconds', document.getElementById('totalFeedSeconds').value);
      formData.append('smallFeedSeconds', document.getElementById('smallFeedSeconds').value);
      formData.append('numSmallFeedings', document.getElementById('numSmallFeedings').value);
      formData.append('soundBeforeMotor', document.getElementById('soundBeforeMotor').value);

      fetch('/savesettings', {
        method: 'POST',
        body: formData
      })
      .then(response => response.text())
      .then(data => alert(data))
      .catch(error => alert("Error: " + error));
    }

    // Status Banner Update
    function updateStatusBanner() {
      const banner = document.getElementById("statusBanner");
      if (motorRunning) {
        banner.style.background = "#e74c3c";
        banner.textContent = "MOTOR RUNNING";
      } 
      else if (soundPlaying) {
        banner.style.background = "#3498db";
        banner.textContent = "SOUND PLAYING";
      } 
      else {
        banner.style.background = "#2ecc71";
        banner.textContent = "System Status: IDLE";
      }
    }
      
    function calculateSchedule() {
      fetch('/calculateschedule')
        .then(response => response.text())
        .then(schedule => {
          document.getElementById('scheduleDisplay').textContent = schedule;
        });
    }
    
    // Manual Sound Function
    function manualSound() {
      if (confirm('Play sound for 3 seconds?')) {
        soundPlaying = true;
        updateStatusBanner();
        fetch('/manualsound?seconds=3')
          .then(() => {
            setTimeout(() => {
              soundPlaying = false;
              updateStatusBanner();
            }, 3000);
          });
      }
    }

    // Manual Feed Function
    function manualFeed() {
      const duration = parseInt(document.getElementById("manualFeedDuration").value) || 5;
      if (confirm(`Run motor for ${duration} seconds?`)) {
        motorRunning = true;
        updateStatusBanner();
        fetch(`/manualfeed?seconds=${duration}`)
          .then(() => {
            setTimeout(() => {
              motorRunning = false;
              updateStatusBanner();
            }, duration * 1000);
          });
      }
    }
    
function togglePause() {
  fetch('/pause')
    .then(r => r.text())
    .then(state => {
      document.getElementById('pauseBtn').textContent =
        state === 'paused' ? 'Resume' : 'Pause';
      // optional: update banner
      document.getElementById('systemStatus').textContent =
        state === 'paused' ? 'PAUSED' : 'ENABLED';
    });
}
    
    function resetWifi() {
      if(confirm('Reset WiFi settings and restart?')) {
        fetch('/resetwifi')
          .then(response => alert('WiFi settings reset. Device will restart.'));
      }
    }
    
    setInterval(updateCurrentTime, 1000);
    setInterval(updateStatusBanner, 1000);
    updateCurrentTime();
    calculateSchedule();
  </script>
</body>
</html>
)rawliteral";


// String logData;  // inactivated to reduce the possiblity of memory overload

void printCurrentTime() {
  time_t now;
  time(&now);
  struct tm *tm = localtime(&now);
  Serial.printf("Time: %s, DST: %s\n", 
               getTimeString(now).c_str(),
               tm->tm_isdst ? "ON" : "OFF");
}

// When motor/sound states change, call:
void sendEvent(const String &state) {
  events.send(state.c_str(), "system_state"); // "motor_on", "sound_on", etc.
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
  struct tm tm = {0};
  tm.tm_hour = doorOpenTime / 3600;
  tm.tm_min = (doorOpenTime % 3600) / 60;
  char buf[6];
  strftime(buf, sizeof(buf), "%H:%M", &tm);
  return String(buf);
}
else if(var == "DOORCLOSETIME") {
  struct tm tm = {0};
  tm.tm_hour = doorCloseTime / 3600;
  tm.tm_min = (doorCloseTime % 3600) / 60;
  char buf[6];
  strftime(buf, sizeof(buf), "%H:%M", &tm);
  return String(buf);
}
  else if(var == "TOTALFEEDSECONDS") return String(totalFeedSeconds);
  else if(var == "SMALLFEEDSECONDS") return String(smallFeedSeconds);
  else if(var == "NUMSMALLFEEDINGS") return String(numSmallFeedings);
  else if(var == "SOUNDBEFOREMOTOR") return String(soundBeforeMotor);
  else if(var == "SCHEDULE") return getScheduleString();

  return String();
}


void logEvent(const String& message) {
  time_t now;
  time(&now);
  struct tm *tm = localtime(&now);
  char buf[20];
  strftime(buf, sizeof(buf), "%H:%M:%S", tm);
  Serial.printf("[%s] %s\n", buf, message.c_str());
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

  for (size_t i = 0; i < feedSchedule.size(); ++i) {
    if (feedSchedule[i].triggerTime == 0) continue;
    
    result += getTimeString(feedSchedule[i].triggerTime) + " - ";
    result += "Sound: " + String(feedSchedule[i].soundDuration) + "s, ";
    result += "Motor: " + String(feedSchedule[i].motorDuration) + "s";
    result += feedSchedule[i].completed ? " (completed)" : "";
    result += "\n";
  }
  
  if (currentEvent >= 0 && static_cast<size_t>(currentEvent) < feedSchedule.size()) {
    result += "\nCurrent Event: " + String(currentEvent) + "\n";
  }
  
  return result;
}

void calculateFeedSchedule()
{
    if (built) return;                 // run only once
    built = true;

    // resize/reset the dynamic schedule
    size_t needed = numSmallFeedings * 2 + 1;
    feedSchedule.assign(needed, FeedEvent{});

    // midnight (local time) in UTC seconds
    time_t now;
    time(&now);
    struct tm *tm = localtime(&now);
    tm->tm_hour = 0;
    tm->tm_min  = 0;
    tm->tm_sec  = 0;
    time_t midnight = mktime(tm);

    // start times for the two feeding windows
    time_t morningStart = midnight + doorOpenTime  - minutesBeforeDoor * 60;
    time_t eveningStart = midnight + doorCloseTime - minutesBeforeDoor * 60;

    // ---------- morning feedings ----------
    unsigned long remainingSeconds = totalFeedSeconds;
    for (size_t i = 0; i < numSmallFeedings && i < feedSchedule.size(); ++i) {
        feedSchedule[i].triggerTime   = morningStart + i * 60;
        feedSchedule[i].soundDuration = soundBeforeMotor;
        feedSchedule[i].motorDuration = (i == numSmallFeedings - 1)
                                        ? remainingSeconds
                                        : smallFeedSeconds;
        remainingSeconds -= feedSchedule[i].motorDuration;
    }

    // ---------- evening feedings ----------
    remainingSeconds = totalFeedSeconds;
    for (size_t i = numSmallFeedings; i < numSmallFeedings * 2 && i < feedSchedule.size(); ++i)
    {
        size_t idx = i - numSmallFeedings;          // 0 … numSmallFeedings-1
        feedSchedule[i].triggerTime   = eveningStart + idx * 60;
        feedSchedule[i].soundDuration = soundBeforeMotor;
        feedSchedule[i].motorDuration = (idx == numSmallFeedings - 1)
                                        ? remainingSeconds
                                        : smallFeedSeconds;
        remainingSeconds -= feedSchedule[i].motorDuration;
    }
}

void syncTimeDaily() {
  time_t now;
  time(&now);
  
  if ((now - lastNTPSyncTime >= SYNC_INTERVAL) || (now < 100000)) {
    configTime(0, 0, "pool.ntp.org");
    setenv("TZ", TZ_INFO, 1);
    tzset();
    
    if(time(&now) && now > 100000) {
      lastNTPSyncTime = now;
      Serial.println("NTP sync successful");
    }
  }
}

void checkSchedule() {
  if (paused || !systemEnabled) return; 
  time_t now;
  time(&now); // Get current time
  
  // Check for new events
  if (currentEvent == -1) {
    for (size_t i = 0; i < feedSchedule.size(); ++i) {
      if (feedSchedule[i].triggerTime != 0 && 
          !feedSchedule[i].completed && 
          now >= feedSchedule[i].triggerTime) {
        currentEvent = i;
        feedSchedule[i].completed = true;
        startSound();
        time(&soundStartTime);
        logEventFmt("Starting event %d", i);
        break;
      }
    }
  }
  
  // Handle current event
  if (currentEvent >= 0) {
    FeedEvent &event = feedSchedule[currentEvent];
    
    // Sound duration check (time_t comparison)
    if (soundPlaying && (now - soundStartTime) >= event.soundDuration) {
      stopSound();
      startMotor();
      time(&motorStartTime);
    }
    
    // Motor duration check (time_t comparison)
    if (motorRunning && (now - motorStartTime) >= event.motorDuration) {
      stopMotor();
      currentEvent = -1;
    }
  }
}

void startMotor() {
  digitalWrite(motor_IN1, HIGH);
  digitalWrite(motor_IN2, LOW);
  motorRunning = true;
  time(&motorStartTime);            // Keep using time() instead of millis()
  events.send("motor_state", "on", millis());
}

void stopMotor() {
  digitalWrite(motor_IN1, LOW);
  digitalWrite(motor_IN2, LOW);
  motorRunning = false;
  events.send("motor_state", motorRunning ? "on" : "off", millis());
}

void startSound() {
  if (soundPlaying) return;

  // initialise DAC once
  static bool dacReady = false;
  if (!dacReady) {
    dac_output_enable(DAC_CHANNEL_1);   // GPIO 25 == DAC_CHANNEL_1
    dacReady = true;
  }

  dacWrite(SPEAKER_PIN, 128);
  soundPlaying = true;
  events.send("on", "sound_state", millis());
  time(&soundStartTime);
}

void stopSound() {
  if (!soundPlaying) return;
  dacWrite(SPEAKER_PIN, 0);
  soundPlaying = false;
  events.send("off", "sound_state", millis());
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

void speakerTest() {
  Serial.println("--- Speaker test ---");
  for (int i = 0; i < 5; i++) {
    dacWrite(SPEAKER_PIN, 128);  // half-scale
    delay(1000);
    dacWrite(SPEAKER_PIN, 0);    // off
    delay(1000);
  }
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
  
  //  WIFI CONNECTION

    // --- static IP (optional) ---
  IPAddress local_IP(192, 168, 68, 210);   // choose yours
  IPAddress gateway(192, 168, 68, 1);
  IPAddress subnet(255, 255, 255, 0);
  IPAddress dns(192, 168, 68, 1);

  WiFi.mode(WIFI_STA);
  WiFi.config(local_IP, gateway, subnet, dns);   // comment out if you prefer DHCP
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("Connecting WiFi");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    Serial.print('.');
    delay(500);
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("\nWiFi connected  IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("\nWiFi failed; entering AP mode for rescue.");
    WiFi.softAP("DuckFeeder-Setup", "12345678");
    Serial.print("AP IP: ");
    Serial.println(WiFi.softAPIP());
  }

  // Initialize hardware
  pinMode(motor_IN1, OUTPUT);
  pinMode(motor_IN2, OUTPUT);

  pinMode(SPEAKER_PIN, OUTPUT);   // not strictly needed, but harmless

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
  
  // // Initialize WiFiManager deactivated
  // WifiManager.startBackgroundTask();
  // WifiManager.fallbackToSoftAp(true);
  // WifiManager.attachWebServer(&webServer);
  // WifiManager.attachUI();

  
  // Web server routes
webServer.on("/beep", HTTP_GET, [](AsyncWebServerRequest *request){
  dacWrite(SPEAKER_PIN, 128);
  delay(200);
  dacWrite(SPEAKER_PIN, 0);
  request->send(200, "text/plain", "beep sent");
});

  webServer.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
    request->send(200, "text/html", index_html, processor);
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
      JsonDocument doc;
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
    built = false; 
    calculateFeedSchedule();
    request->send(200, "text/plain", getScheduleString());
  });
  

  webServer.on("/manualsound", HTTP_GET, [](AsyncWebServerRequest *request){
    if (request->hasParam("seconds")) {
      startSound();
      request->send(200, "text/plain", "Sound started");
    }
  });
    
  webServer.on("/pause", HTTP_GET, [](AsyncWebServerRequest *request){
    paused = !paused;
    logEvent(paused ? "System PAUSED" : "System RESUMED");
    request->send(200, "text/plain", paused ? "paused" : "running");
  });

  webServer.on("/resetwifi", HTTP_GET, [](AsyncWebServerRequest *request){
    WiFi.disconnect(true);
    request->send(200, "text/plain", "WiFi settings cleared. Restarting...");
    delay(1000);
    ESP.restart();
  });

    // Start web server
    webServer.begin();
    logEvent("HTTP server started");

    ElegantOTA.begin(&webServer);   // works with your existing AsyncWebServer

    events.onConnect([](AsyncEventSourceClient *client) {
      if (client->lastId()) {
        Serial.printf("Client reconnected! Last ID: %s\n", client->lastId());
      }
      client->send("hello!", NULL, millis(), 1000); // Initial message
    });
    webServer.addHandler(&events); // Register the event handler


    if(WiFi.status() == WL_CONNECTED) {
      if (MDNS.begin("duckfeeder")) { // Name your device
        Serial.println("mDNS started: http://duckfeeder.local");
      }
   syncTimeDaily(); // Initial sync of time (once daily)
  } else {
    Serial.println("WiFi not connected - can't sync time");
  }
}


void loop() {
  static time_t lastHourCheck = 0;
  time_t now;
  time(&now);

  ElegantOTA.loop();

  static unsigned long lastPrint = 0;
  if(millis() - lastPrint > 60000) {
    printCurrentTime();
    lastPrint = millis();
  }

    // Handle motor timeout
  // Motor timeout (60 seconds max)
  if (motorRunning && (now - motorStartTime) > 60) {
    stopMotor();
    events.send("motor_error", "timeout", millis());
  }
  
    // Handle sound timeout
  if (soundPlaying) {
    // Check if sound should stop (either from schedule or manual trigger)
    if ((currentEvent == -1 && (now - soundStartTime >= runDuration)) || 
        (currentEvent >= 0 && (now - soundStartTime >= feedSchedule[currentEvent].soundDuration))) {
      stopSound();
    }
  }
  
  // Handle button press
  if (digitalRead(buttonPin) == LOW && millis() - lastButtonPress > debounceDelay) {
    lastButtonPress = millis();
    if (motorRunning) stopMotor(); else startMotor();
    delay(100);
  }
  
  if (motorRunning && (now - motorStartTime) > 60) {  // 60 second timeout
    stopMotor();
    events.send("motor_error", "timeout", millis());
  }
  // Check schedule if system is enabled
  if (systemEnabled) {
    checkSchedule();
  }
  
  delay(100);
}
