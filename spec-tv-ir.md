# Spec: Röststyrd tv via IR ("Stäng av tv:n")

Status: idé / förstudie. Ingen kod är skriven. Läs igenom, verifiera antagandena i fas 0 och stäm av med ägaren innan fas 2.

## Mål

Ägaren säger "Stäng av tv:n" eller "Sätt på tv:n". Roboten vrider sig mot tv:n, kontrollerar med kameran om tv:n är på eller av, skickar av/på-koden via IR om det behövs, bekräftar resultatet och vrider tillbaka mot ägaren.

Tv: **Philips 70PUS7855/12** (2020, Saphi OS). Fjärrkontrollen använder RC6.

## Hårdvara (från `lib/StackChan-BSP`)

- IR-sändare: GPIO 5 (`examples/IR/Send`)
- IR-mottagare: GPIO 10 (`examples/IR/Receive`)
- Bibliotek: IRremoteESP8266 (RC6 stöds, inklusive toggle-bit)
- Vridning: `motion.h` har `rotateYaw(velocity)` för fri rotation och `getCurrentYawAngle()` för återkoppling. `ServoGestureController` begränsar i dag X till -1280..1280 (ungefär ±128°).

## Kända fallgropar

1. **`lib_ignore = IRremoteESP8266`** finns i `platformio.ini`. Ta reda på varför den lades dit (git log/blame) innan den tas bort. Det kan finnas en konflikt eller en storleksorsak.
2. **Av/på är en gemensam kod.** Philips har bara ett kommando som växlar mellan av och på. Därför krävs tillståndskontroll med kameran, se fas 3.
3. **RC6-toggle-biten:** skicka **ett** knapptryck. Två sändningar med växlad toggle-bit räknas som två tryck, så tv:n stängs av och sätts på direkt igen. Upprepningar måste ha samma toggle-bit.
4. **Egen signal:** mottagaren hör robotens egen sändning. Pausa eller ignorera mottagaren under och strax efter sändning.
5. **Ägare av hårdvaran:** följ husreglerna i `firmware/src/AGENTS.md`. Ren logik ska ligga i en testad `*Policy.h`, servon ska gå genom befintlig motorägare, WakeNet ska spärras under servorörelse och nätverk/TLS ska inte konkurrera med Live.

## Fas 0: verifiering på riktiga roboten (inga produktionsändringar)

Fristående testskisser eller ett diagnosläge:

- [ ] **Var sitter IR-dioden?** Följer den med vridningen eller sitter den i den fasta foten? Kontrollera med mobilkamera medan Send-exemplet körs, där dioden blinkar lila. *Om den sitter i foten hjälper vridningen inte, och fas 2 stryks.*
- [ ] **Avkoda fjärrkontrollen:** kör Receive-exemplet och tryck på av/på-knappen. Notera protokoll (förväntat RC6), adress och kommando.
- [ ] **Reflexer:** skicka koden när roboten är vänd mot ägaren. Fungerar det ändå via väggar och tak? I så fall kan fas 2 vara valfri.
- [x] **Vridning (testad 2026-12-08, lokalt testkommando `yaw read|home|pos <0,1°>|rot <hast> <ms>` i USB-konsolen):** positionsläge når -143°..+168° (servots råvärde 0..1000, noll 460, 0,3125°/steg; BSP:ns gräns ±128° måste vidgas till -1430..1680). Ett helt varv för hand: avläsningen följer jämnt, blind fläck ~48° strax vänster om rakt bakåt (168°..216° vänster), där servot varken kan läsa eller hålla vinkel. Fläcken sitter i mekaniken och kan inte flyttas med nollpunkten. Kablaget tål ett helt varv. Frikopplat (PWM 0) glider huvudet sakta tillbaka. **Tv-riktning: +162° (yaw pos 1620, vänster sett framifrån)**, efter att ägaren vridit roboten ~20° på sin pedestal. Pitch: "lite ner" mot tv:n, inte uppmätt än.
- [x] **IR-test 2026-12-08 (branch `ir-experiment`, USB-kommandon `ir rc6 <adr> <kmd>`, `ir learn`, `ir replay [khz]`, `ir led <ms>`):** mottagaren på GPIO 10 läste ägarens fjärr direkt: **RC6 mode 0, adress 0, kommando 12 (0x0C), toggle 0** (leader 2700/890 µs, t≈444 µs). Egen RC6-sändning (RMT, 36 kHz, 33 %) och uppspelning av den inspelade ramen: tv:n reagerade aldrig (10+ försök, olika riktningar). `ir led` (GPIO 5 konstant hög, readback=1): mobilkameran såg **inget sken**, men samma kamera ser fjärrens IR. M5Stack-dokumentation: IR_SEND = G5 i kroppen (inte i CoreS3-huvudet), ingen extra strömaktivering i exemplen; placering/riktning/räckvidd står inte. Andra M5-produkter har kända svaga IR-dioder (50–60 cm). **Nästa test:** robotens fot 30–50 cm från tv:ns IR-mottagare, `ir rc6 0 12` en gång. Fungerar inte det: extern IR-sändare med transistordrivning i en Grove-port (t.ex. M5 IR-unit) eller fråga M5Stack. OBS: huvudet i den blinda fläcken läser skräpvärden och fastnar (yaw home gör inget); den riktiga funktionen måste knuffa ut huvudet med PWM åt rätt håll först. PWM-hastighet: velocity 300 ≈ 110°/s; positiv velocity minskar vinkeln.
- [ ] **GPIO 5/10:** säkerställ att stiften inte redan används av något annat i firmwaren.
- [ ] (Valfritt) Testa om det finns separata av- och på-koder i RC6 nära av/på-kommandot. Gamla Philips-modeller hade sådana. Räkna inte med det.

## Fas 1: IR-modul och inlärning

- `IrRemote.{h,cpp}` och `IrRemotePolicy.h` (ren, testad):
  - `learn(timeoutMs)`: tar emot en kod och sparar protokoll, bitar och värde. Rådata används som reserv om protokollet är okänt.
  - `send(code)`: skickar exakt ett knapptryck med korrekt RC6-toggle.
- Lagring: egen liten LittleFS-fil, t.ex. `/ir_devices.json`, i samma stil som `/home_scenes.json`:
  ```json
  { "devices": [ { "name": "tv", "code": { "proto": "RC6", "bits": 20, "value": "0x..." }, "yaw": 1750 } ] }
  ```
- Inlärningsflöde (touchmeny och Command Hub): **"Lär in tv"**. Ägaren riktar roboten mot tv:n och trycker på fjärrkontrollens av/på-knapp. Roboten sparar koden **och** aktuell vinkel (`getCurrentYawAngle()`), så ägaren behöver aldrig ange några grader.
- API: `/api/ir` (lista, lär in, testsänd, radera) på samma autentiserade route-tabell som övriga.
- Tester: policy för koddata och validering, toggle-hantering, JSON-format.

## Fas 2: vridning till sparad vinkel (om fas 0 visar att den behövs)

- Ny rörelse "vänd mot vinkel och tillbaka" via `ServoGestureController` eller en tydlig utökning av den. Lägg inte till en andra motorägare.
- Om målvinkeln ligger utanför ±128°: använd `rotateYaw` med återkoppling från `getCurrentYawAngle()`, med timeout och säker stopp. Lägg gränser och logik i en testad policy.
- Spärra WakeNet under rörelsen, enligt befintlig regel.
- Återvänd till ägaren, alltså tidigare ankare eller neutral, även vid fel eller avbrott.

## Fas 3: tillståndskontroll med kamera

- Efter vridningen tar roboten en bild med `CameraCapture`.
- Enklast och billigast är att räkna ut medelljusstyrkan i en liten bild och jämföra med ett tröskelvärde. Kalibrera tröskeln vid inlärningen genom att ta en bild med tv:n av och en med tv:n på. Ambilight gör skillnaden tydlig.
- Alternativ: låt Gemini avgöra via befintliga `look_with_camera`. Det är långsammare och kräver nätverk.
- Logik:
  - "stäng av" + skärmen lyser → skicka koden
  - "stäng av" + skärmen mörk → "Den är redan avstängd", skicka inget
  - "sätt på" → spegelvänt
  - Efter sändning: vänta några sekunder, ta en ny bild och bekräfta. Vid misslyckande: säg det och skicka **inte** igen automatiskt.

## Fas 4: röst och appar

- Nytt Gemini-verktyg i `GeminiToolBridge`, t.ex. `control_tv`:
  - `action`: `on` | `off` | `toggle`
  - `device`: valfritt, default `tv`, för framtida apparater
  - Deklareras bara när en enhet är inlärd, samma mönster som `control_lights`.
  - Körs asynkront, med samma mönster som SmartHome-verktygen: start/poll och resultat på huvudtråden.
- Appbyggaren (senare): åtgärden "skicka IR-kod" och utlösaren "IR-kod mottagen".

## Utanför scope (än så länge)

- Volym, kanal och andra apparater. Datamodellen ska dock tillåta flera enheter.
- Nätverksstyrning av tv:n. Det är oklart om Saphi-modellen har ett användbart nätverks-API.

## Klart när

- [ ] Fas 0-frågorna är besvarade och dokumenterade i roadmap.
- [ ] "Stäng av tv:n" fungerar från röst, med kamerakontroll och utan dubbeltryck.
- [ ] Roboten är alltid tillbaka vänd mot ägaren efteråt.
- [ ] Nya policies har C++-tester och alla befintliga tester är gröna.
