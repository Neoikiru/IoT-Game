## Architecture & Design

### Code Architecture

The application follows a **Event-Driven Architecture** using the Publisher/Subscriber method (MQTT). The codebase is divided into two distinct firmware environments

#### **A. The Client (Sensor Node)**

* **Role:** Handles hardware abstraction, signal processing and visualization
* **Key Components:**
* **`Sensor Fusion Layer`**: Reads raw data from the (ToF) and Light Sensor. It applies a **1D Kalman Filter** (`SimpleKalman`) to the ToF data to remove noise
* **`Logic Layer`**: Calculates the `User Frequency` based on the filtered distance and the sensitivity modifier determined by the Light Sensor (Precision vs Coarse mode)
* **`Presentation Layer`**: Renders two sine waves (Target vs User) and the LED status ring
* **`Fallback Manager`**: Automatically detects sensor failures during boot and switches to IMU input if TOF failed to intialize



#### **B. The Gateway (Game Server)**

* **Role:** Authoritative game state manager and network hub
* **Key Components:**
* **`GameEngine Class`**: A finite state machine that tracks the current Stage (0-3), generates random Target Frequencies, and validates Win Conditions
* **`Network Manager`**: Hosts the WiFi AP and the internal MQTT Broker (`PicoMQTT`). It manages "Lobbies" by dynamically switching topic subscriptions
* **`Telemetry Agent`**: Pushes game metrics (Match %, Frequencies) to an InfluxDB



#### **C. Shared Resources**

* **`SharedTypes.h`**: Defines the JSON keys and Topic structures to ensure protocol consistency between devices
* **`Secrets.h`**: Stores credentials for WiFi and InfluxDB

---

### Application Diagram

This diagram illustrates the data flow between the User, the Client, the Gateway, and the DB

```mermaid
graph TD
    subgraph "Device A: Client (Field Unit)"
        User[User Hand] -->|Distance| ToF[Unit ToF]
        User -->|Cover/Uncover| Light[Unit Light]
        ToF -->|Raw Data| Kalman[Kalman Filter]
        Light -->|State| Sens[Sensitivity Logic]
        Kalman --> Logic[Freq Calculation]
        Sens --> Logic
        Logic -->|Draw| ScreenA[Display]
        Logic -->|JSON: /input| MQTT_C[MQTT Client]
    end

    subgraph "Device B: Gateway (Host)"
        MQTT_B[MQTT Broker] -->|JSON: /input| Engine[Game Engine]
        Engine -->|Validation| State[Game State]
        State -->|JSON: /status| MQTT_B
        MQTT_B -->|Topic Update| MQTT_C
        State -->|Metrics| Influx[InfluxDB Client]
    end

    subgraph "External Infrastructure"
        Influx -->|HTTP Write| DB[(InfluxDB)]
        DB -->|Query| Grafana[Grafana Dashboard]
    end

    MQTT_C <==>|WiFi / MQTT| MQTT_B

```

---

### Test Scenarios

#### **Scenario 1: Sensor Interaction & Fusion**

* **Goal:** Verify that Sensor A (Light) modifies the behavior of Sensor B (ToF)
* **Pre-condition:** System is running, Light Sensor is uncovered (Precision Mode)
* **Step 1:** Move hand 5cm above ToF sensor
* *Expected Result:* The Green Wave frequency changes slightly (Fine movement)


* **Step 2:** Cover the Light Sensor with a finger
* *Expected Result:* UI displays "MODE: COARSE"


* **Step 3:** Move hand 5cm above ToF sensor again
* *Expected Result:* The Green Wave frequency changes significantly (Coarse tuning)


* **Status:** Passed

#### **Scenario 2: Fallback**

* **Goal:** Verify system stability when sensors are missing
* **Pre-condition:** Power on the client without TOF sensor
* **Step 1:** Observe boot sequence
* *Expected Result:* Screen displays "TOF ERR: FAIL!" and switches to UI "[FALLBACK: GYRO]"


* **Step 2:** Tilt the device (in some direction, its kinda chaotic)
* *Expected Result:* The Green Wave frequency (should) change based on pitch angle


* **Step 3:** Press Button C.
* *Expected Result:* Mode toggles between Precision/Coarse without Light Sensor


* **Status:** Passed

#### **Scenario 3: Dynamic Switching**

* **Goal:** Verify runtime change of MQTT topics
* **Pre-condition:** Both devices connected to `wave1`
* **Step 1:** Press Button B on the Gateway
* *Expected Result:* Gateway broadcasts new config. Both screens display that topic changed


* **Step 2:** Move hand on Client
* *Expected Result:* Gateway receives data on the new topic


* **Status:** Passed

#### **Scenario 4: Win Condition & Graphics**

* **Goal:** Verify game logic and visual feedback
* **Step 1:** Match the Green Wave with the Red Wave (Match > 95%)
* *Expected Result:* LED Ring pulses Green


* **Step 2:** Hold position for 2 seconds
* *Expected Result:* Stage counter increments


* **Step 3:** Repeat for 3 stages
* *Expected Result:* Screen clears, "Matrix" animation plays, "SYSTEM SECURED" text appears


* **Status:** Passed