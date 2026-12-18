import { ref, onValue } from "https://www.gstatic.com/firebasejs/10.14.1/firebase-database.js";
import { db } from "./firebase.js";

const UID = "nRBuTNnbYQczXPsiNkKUCU5uWeh1";

export function listenToFathom(setReadings) {
  const fathomRef = ref(db, `users/${UID}/FATHOM/device_01/latest`);

  const unsubscribe = onValue(
    fathomRef,
    (snapshot) => {
      const data = snapshot.val();
      console.log("Firebase data:", data);
      setReadings(data);
    },
    (error) => {
      console.error("Firebase read error:", error);
    }
  );

  return unsubscribe;
}