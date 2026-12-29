# MINI Proef 2

**Doel** — controleren of de radio een veranderende albumhoes tijdens één nummer laat zien. De kaart is een getekende proefroute zonder gps. De app gebruikt geen internet. Laat de auto geparkeerd staan.

## Op je Mac

1. Pak de ZIP uit. Open MINIProef2.xcodeproj in Xcode.
2. Selecteer MINIProef2 bij Targets en kies onder Signing & Capabilities je Personal Team. Gebruik een eigen unieke Bundle Identifier als Xcode daarom vraagt. De standaardnaam is anders dan bij versie 1.
3. Kies je iPhone en druk op ⌘R. Laat versie 1 staan voor vergelijking.

## In de MINI

1. Zet het volume laag. Sluit je iPhone via USB aan en kies de USB-speler. Open de grote albumhoes zoals bij versie 1. Controleer of de app USBAudio toont zodra het geluid speelt.
2. Film beide schermen tegelijk met een tweede toestel, liefst op 60 fps. Houd beide nummers scherp in beeld. Start de film vóór de proef en film na afloop nog vijf seconden door.
3. Kies Kaart en 1 fps. Laat ‘Titel ook wijzigen’ uit. Tik op Start 20 s. De nummers horen op de iPhone te veranderen. Raak de mediaknoppen tijdens de meting niet aan.
4. Blijft de hoes op de MINI staan? Herhaal met ‘Titel ook wijzigen’ aan. Let op het nummer IN de afbeelding. De tekst kan los veranderen. Als de hoes bij beide proeven stilstaat, hebben hogere snelheden voorlopig weinig zin.
5. Als de hoes meebeweegt, test dan 2 en 5 fps en daarna eventueel 10, 15 en 30. Patroon toont een bewegende stip met wisselende achtergrond voor extra contrast.
6. Tik na elke proef op Log om de meting te bewaren. Een nieuwe proef vervangt de tijdstippen van de vorige. Stop beëindigt het geluid en wist de hoes uit de mediasessie. Een pauze, nummerwissel of verlaten van de app breekt een lopende meting af.

## Wat meet je?

De iPhone telt hoe vaak de app in 20 seconden een genummerde hoes bij iOS heeft aangemeld. Het log bevat de tijd na elke aanmelding. iOS of de MINI kan beelden overslaan. De app ontvangt geen tijdstip van weergave op de radio.

Open Meting.html op je computer en kies de film. De video blijft lokaal.

- **Vertraging** — markeer het eerste verschijnen van hetzelfde nummer op elk scherm. Neem minstens drie verschillende nummers uit het midden van de test. Gebruik de mediaan. Dit meet het zichtbare verschil tussen schermen, inclusief beeldverwerking. De USB-tijd afzonderlijk blijft onbekend.
- **Zichtbare fps** — kies bijvoorbeeld tien seconden midden in de test. Tel alleen zichtbare wissels van nummer IN de MINI-hoes na het begin tot en met het einde. Van 002 direct naar 006 is één wissel. Bij stilstaand beeld zijn er nul wissels. Voor ontbrekende nummers is er geen vertragingsmeting.
- **Nauwkeurigheid** — bij 30 opnamebeelden per seconde zit ongeveer 33 ms tussen beelden, bij 60 ongeveer 17 ms. Zoeken in de browser kan afronden. Een nieuwe proef begint weer met 001. Combineer geen nummers uit verschillende proeven.

Dit is een test van de bestaande muziekspeler. Er wordt geen CarPlay-sessie gestart en de MINI krijgt geen nieuwe software.
