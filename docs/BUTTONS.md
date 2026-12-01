# PCB4_1 / DSH-01 input contract

Bit 0 is the LSB of RF/SPI byte 4. The PC HID report is four little-endian bytes with no report ID. Usage page Button, usages 1..23, followed by nine constant zero bits. TX and RX both neutralize opposing directions and clear all F keys when tournament lock is set. K identifiers reference the P1 mechanical drawing. A1..A14 are independent assignable actions.

|Wire bit|P1 key|Logical action|PC HID button|
|---:|---|---|---:|
|0|K07|Up|1|
|1|K02|Down|2|
|2|K01|Left|3|
|3|K03|Right|4|
|4|K04|A1|5|
|5|K05|A2|6|
|6|K06|A3|7|
|7|K08|A4|8|
|8|K09|A5|9|
|9|K10|A6|10|
|10|K11|A7|11|
|11|K12|A8|12|
|12|K13|A9|13|
|13|K14|A10|14|
|14|K15|A11|15|
|15|K16|A12|16|
|16|K17|A13|17|
|17|K18|A14|18|
|18|F1|Options/Start|19|
|19|F2|Share/Select|20|
|20|F3|Home|21|
|21|F4|Touchpad-click|22|
|22|F5|Capture|23|
