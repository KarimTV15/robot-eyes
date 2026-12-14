# Schriften

Die UI-Schriften in `src/ui/fonts/*.h` sind Bitmap-Rasterungen (4-Bit-Alpha) von

**Source Han Sans JP** (Normal 400, Bold 700)
Copyright 2014–2021 Adobe (http://www.adobe.com/), mit dem reservierten Schriftnamen „Source“.

Die Schrift steht unter der **SIL Open Font License, Version 1.1** (<https://openfontlicense.org>).
Die gerasterten Teilmengen sind modifizierte Fassungen im Sinne der OFL. Deshalb tragen sie im Projekt nicht den reservierten Namen „Source“, sondern heißen `Title`, `Small`, `Heading` und `Digits`. Sie werden ausschließlich zusammen mit dieser Software weitergegeben und nicht einzeln verkauft.

Erzeugt mit `tools/fontgen` (Windows GDI) aus der auf Windows 11 installierten Schrift:

```powershell
fontgen src\ui\fonts\FontTitle.h   Title   "Source Han Sans JP" 400 22 latin
fontgen src\ui\fonts\FontSmall.h   Small   "Source Han Sans JP" 400 17 latin
fontgen src\ui\fonts\FontHeading.h Heading "Source Han Sans JP" 700 22 latin
fontgen src\ui\fonts\FontDigits.h  Digits  "Source Han Sans JP" 700 52 digits
```

Zeichenumfang: ASCII, Latin-1 (inkl. ä ö ü ß é …), – — ‘ ’ “ ” • … €. Andere Zeichen (z. B. Emoji) erscheinen als Ersatzzeichen.
