#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>

#define MAX_SSIDS 20
#define LED_PIN 2

// ------------------ GLOBALS ------------------
WebServer server(80);
DNSServer dnsServer;
Preferences prefs;

WiFiClientSecure espClient;
PubSubClient client(espClient);

const char* ap_ssid = "ESP32_Setup";
const char* ap_pass = "12345678";

// MQTT CONFIG (UNCHANGED)
const char* mqtt_server = "182af61f63334ba9b5d5d43d70724571.s1.eu.hivemq.cloud";
const int mqtt_port = 8883;

const char* mqtt_user = "harsh";
const char* mqtt_pass = "It123456";

const char* topic_sub = "device/led/control";
const char* topic_pub = "device/led/status";

String ssidList[MAX_SSIDS];
int ssidCount = 0;

bool isConnected = false;

// ------------------ LED ------------------
void blinkFast() {
    digitalWrite(LED_PIN, HIGH);
    delay(100);
    digitalWrite(LED_PIN, LOW);
    delay(100);
}

void blinkSlow() {
    digitalWrite(LED_PIN, HIGH);
    delay(500);
    digitalWrite(LED_PIN, LOW);
    delay(500);
}

// ------------------ WIFI SCAN ------------------
void scanWiFi() {
    Serial.println("[SCAN] Scanning WiFi...");

    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    delay(1000);

    int n = WiFi.scanNetworks();
    ssidCount = min(n, MAX_SSIDS);

    for (int i = 0; i < ssidCount; i++) {
        ssidList[i] = WiFi.SSID(i);
        Serial.println("[FOUND] " + ssidList[i]);
    }

    WiFi.scanDelete();
}

// ------------------ HTML ------------------
String getHTML() {
    String page = "<html><body>";
    page += "<h2>Select WiFi</h2>";
    page += "<form action='/connect' method='POST'>";

    for (int i = 0; i < ssidCount; i++) {
        page += "<input type='radio' name='ssid' value='" + ssidList[i] + "'>";
        page += ssidList[i] + "<br>";
    }

    page += "<br>Password: <input type='password' name='pass'><br><br>";
    page += "<input type='submit' value='Connect'>";
    page += "</form>";

    page += "<br><a href='/manual'>Manual Entry</a>";
    page += "</body></html>";
    return page;
}

// ------------------ ROUTES ------------------
void handleRoot() {
    server.send(200, "text/html", getHTML());
}

void handleManual() {
    String page = "<h2>Manual WiFi Setup</h2>";
    page += "<form action='/connect' method='POST'>";
    page += "SSID: <input name='ssid'><br><br>";
    page += "Password: <input type='password' name='pass'><br><br>";
    page += "<input type='submit' value='Save & Connect'>";
    page += "</form>";

    server.send(200, "text/html", page);
}

// ------------------ SAVE WIFI ------------------
void handleConnect() {
    String ssid = server.arg("ssid");
    String pass = server.arg("pass");

    Serial.println("[INPUT] SSID: " + ssid);

    prefs.begin("wifi", false);
    prefs.putString("ssid", ssid);
    prefs.putString("pass", pass);
    prefs.end();

    server.send(200, "text/html", "<h3>Saved! Rebooting...</h3>");
    delay(1500);
    ESP.restart();
}

// ------------------ MQTT CALLBACK (FIXED ONLY HERE) ------------------
void mqttCallback(char* topic, byte* payload, unsigned int length) {
    String msg;

    for (int i = 0; i < length; i++) {
        msg += (char)payload[i];
    }

    Serial.println("[MQTT] Received: " + msg);

    if (msg == "ON") {
        digitalWrite(LED_PIN, LOW);   // ✅ FIXED
        client.publish(topic_pub, "LED ON");
    } 
    else if (msg == "OFF") {
        digitalWrite(LED_PIN, HIGH);  // ✅ FIXED
        client.publish(topic_pub, "LED OFF");
    }
}

// ------------------ MQTT CONNECT ------------------
void connectMQTT() {
    while (!client.connected()) {
        Serial.println("[MQTT] Connecting...");

        String clientId = "ESP32_" + String(random(1000, 9999));

        if (client.connect(clientId.c_str(), mqtt_user, mqtt_pass)) {
            Serial.println("[MQTT] Connected!");
            client.subscribe(topic_sub);
        } else {
            Serial.print("[MQTT] Failed: ");
            Serial.println(client.state());
            delay(2000);
        }
    }
}

// ------------------ CONNECT SAVED WIFI ------------------
bool connectSavedWiFi() {
    prefs.begin("wifi", true);
    String ssid = prefs.getString("ssid", "");
    String pass = prefs.getString("pass", "");
    prefs.end();

    if (ssid == "") {
        Serial.println("[INFO] No saved WiFi");
        return false;
    }

    Serial.println("[AUTO] Connecting to: " + ssid);

    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid.c_str(), pass.c_str());

    int timeout = 20;
    while (WiFi.status() != WL_CONNECTED && timeout--) {
        blinkSlow();
    }

    if (WiFi.status() == WL_CONNECTED) {
        Serial.println("\n[SUCCESS] Connected!");
        Serial.println(WiFi.localIP());
        return true;
    }

    Serial.println("\n[FAILED] WiFi connect failed");
    return false;
}

// ------------------ START AP ------------------
void startAPMode() {
    Serial.println("[MODE] AP MODE");

    scanWiFi();

    WiFi.mode(WIFI_AP);
    WiFi.softAP(ap_ssid, ap_pass);

    Serial.println("[AP IP]: " + WiFi.softAPIP().toString());

    dnsServer.start(53, "*", WiFi.softAPIP());

    server.on("/", handleRoot);
    server.on("/manual", handleManual);
    server.on("/connect", HTTP_POST, handleConnect);
    server.onNotFound([]() {
        server.sendHeader("Location", "/");
        server.send(302, "text/plain", "");
    });

    server.begin();
}

// ------------------ SETUP ------------------
void setup() {
    Serial.begin(115200);

    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, HIGH); // ✅ default OFF

    Serial.println("\n[BOOT] ESP32 Starting...");

    if (connectSavedWiFi()) {
        isConnected = true;

        espClient.setInsecure();
        client.setServer(mqtt_server, mqtt_port);
        client.setCallback(mqttCallback);

    } else {
        startAPMode();
    }
}

// ------------------ LOOP ------------------
void loop() {

    if (Serial.available()) {
        String cmd = Serial.readString();
        cmd.trim();

        if (cmd == "reset") {
            Serial.println("[RESET] Clearing WiFi");
            prefs.begin("wifi", false);
            prefs.clear();
            prefs.end();
            ESP.restart();
        }
    }

    if (!isConnected) {
        dnsServer.processNextRequest();
        server.handleClient();
        blinkFast();
    } 
    else {
        if (!client.connected()) {
            connectMQTT();
        }

        client.loop();

        static unsigned long lastMsg = 0;
        if (millis() - lastMsg > 5000) {
            lastMsg = millis();
            client.publish(topic_pub, "Device Alive");
        }
    }
}