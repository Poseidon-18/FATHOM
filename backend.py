
import os
import csv
import json
from datetime import datetime, timezone

import firebase_admin
from firebase_admin import credentials, db
from fastapi import FastAPI, HTTPException
from pydantic import BaseModel

# ---------------- CONFIGURATION ----------------

USER_UID = "nRBuTNnbYQczXPsiNkKUCU5uWeh1"

DATABASE_URL = (
    "https://fathom-b6262-default-rtdb.asia-southeast1.firebasedatabase.app"
)

DEVICE_ID = "device_01"
CSV_FILE = "fathom_data.csv"
KEY_FILE = "serviceAccountKey.json"

# ---------------- FIREBASE SETUP ----------------

if not firebase_admin._apps:
    if not os.path.exists(KEY_FILE):
        raise FileNotFoundError(
            "serviceAccountKey.json not found in project folder."
        )

    credential = credentials.Certificate(KEY_FILE)

    firebase_admin.initialize_app(
        credential,
        {"databaseURL": DATABASE_URL}
    )

firebase_path = f"users/{USER_UID}/FATHOM/{DEVICE_ID}"

# ---------------- FASTAPI ----------------

app = FastAPI(title="FATHOM Backend")

# ---------------- DATA MODEL ----------------

class SensorData(BaseModel):
    depths: list[float]
    boat_tilt: float = 0
    water_temp: float = 0
    latitude: float = 0
    longitude: float = 0
    gps_hdop: float = 99


# ---------------- CSV SETUP ----------------

CSV_HEADERS = [
    "timestamp",
    "depth",
    "ping_spread",
    "good_pings",
    "confidence",
    "boat_tilt",
    "water_temp",
    "latitude",
    "longitude",
    "gps_hdop"
]

if not os.path.exists(CSV_FILE):
    with open(CSV_FILE, "w", newline="") as file:
        csv.writer(file).writerow(CSV_HEADERS)


# ---------------- PROCESS READINGS ----------------

def process_readings(data: SensorData):

    valid_depths = [
        value for value in data.depths
        if 0 <= value <= 500
    ]

    if not valid_depths:
        raise ValueError("No valid depth readings received.")

    average_depth = sum(valid_depths) / len(valid_depths)

    ping_spread = max(valid_depths) - min(valid_depths)

    good_pings = len(valid_depths)

    if good_pings >= 8 and ping_spread <= 5:
        confidence = "HIGH"
    elif good_pings >= 5:
        confidence = "MEDIUM"
    else:
        confidence = "LOW"

    return {
        "timestamp": datetime.now(timezone.utc).isoformat(),
        "depth": round(average_depth, 2),
        "ping_spread": round(ping_spread, 2),
        "good_pings": good_pings,
        "confidence": confidence,
        "boat_tilt": data.boat_tilt,
        "water_temp": data.water_temp,
        "latitude": data.latitude,
        "longitude": data.longitude,
        "gps_hdop": data.gps_hdop
    }


# ---------------- SAVE TO CSV ----------------

def save_csv(reading):

    with open(CSV_FILE, "a", newline="") as file:
        writer = csv.DictWriter(file, fieldnames=CSV_HEADERS)
        writer.writerow(reading)


# ---------------- UPLOAD TO FIREBASE ----------------

def upload_firebase(reading):

    device_ref = db.reference(firebase_path)

    device_ref.child("latest").set(reading)

    device_ref.child("history").push(reading)


# ---------------- API ROUTES ----------------

latest_reading = {}


@app.get("/")
def home():
    return {"message": "FATHOM Backend Running"}


@app.get("/api/health")
def health():
    return {"status": "online"}


@app.post("/api/readings")
def receive_readings(data: SensorData):

    global latest_reading

    try:
        reading = process_readings(data)

        save_csv(reading)

        upload_firebase(reading)

        latest_reading = reading

        print("\n---------------------------")
        print("FATHOM LOGGER")
        print("---------------------------")
        print(f"Depth       : {reading['depth']} cm")
        print(f"Ping spread : {reading['ping_spread']} cm")
        print(f"Good pings  : {reading['good_pings']} out of {len(data.depths)}")
        print(f"Confidence  : {reading['confidence']}")
        print(f"Boat tilt   : {reading['boat_tilt']} degrees")
        print(f"Water temp  : {reading['water_temp']} C")
        print(f"Location    : {reading['latitude']}, {reading['longitude']}")
        print(f"GPS HDOP    : {reading['gps_hdop']}")

        return {
            "status": "success",
            "message": "Readings saved to CSV and Firebase",
            "data": reading
        }

    except Exception as error:
        raise HTTPException(status_code=500, detail=str(error))


@app.get("/api/latest")
def get_latest():

    if not latest_reading:
        return {}

    return latest_reading


@app.get("/api/readings")
def get_readings():

    try:
        return db.reference(
            f"{firebase_path}/history"
        ).get() or {}
    except Exception as error:
        raise HTTPException(status_code=500, detail=str(error))


@app.delete("/api/readings")
def delete_readings():

    global latest_reading

    try:
        db.reference(f"{firebase_path}/history").delete()
        db.reference(f"{firebase_path}/latest").delete()

        latest_reading = {}

        return {"message": "Firebase readings deleted"}

    except Exception as error:
        raise HTTPException(status_code=500, detail=str(error))
