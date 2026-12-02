GUI GOI MAU BANG HERCULES + USB-TTL

Du lieu duoc chuyen truc tiep tu result of encoder/transmit_uart.log.

CAC FILE
  temp.hex.txt: copy ca dong vao o Send, tick HEX; gui 48 byte TEMP.
  humd.hex.txt: copy ca dong vao o Send, tick HEX; gui 76 byte HUMD.
  temp.bin: goi TEMP nhi phan 48 byte.
  humd.bin: goi HUMD nhi phan 76 byte.
  batch.bin: TEMP noi tiep HUMD, tong 124 byte.

NOI DAY DE GUI VA XEM KET QUA BANG CUNG MOT USB-TTL
  USB-TTL TXD -> ESP kenh GPIO16 (nhan du lieu).
  USB-TTL RXD <- ESP kenh GPIO17 (du lieu sau kenh AWGN).
  USB-TTL GND -- ESP kenh GND.
  Dung muc tin hieu TXD 3.3 V. Khong noi tin hieu 5 V/RS-232 vao GPIO.
  Cap nguon ESP bang USB cua board; de chan VCC cua USB-TTL trong.

  Neu da co ESP thu that, noi GPIO17 cua kenh vao UART RX cua ESP thu
  va noi chung GND. Chan RXD cua USB-TTL chi can neu muon quan sat goi.

THAO TAC
  1. Nap firmware ESP kenh.
  2. Mo Serial Monitor tren COM cua board ESP; nhap sigma=0 roi Enter.
  3. Mo Hercules, tab Serial, chon COM cua USB-TTL (khac COM console ESP).
     Baud=115200, Data size=8, Parity=none, Handshake=OFF, Mode=Free.
     Dung 1 stop bit (8N1). Bam Open.
  4. Copy NOI DUNG temp.hex.txt vao o Send. Tick HEX canh chinh o do.
     Gui ca goi trong mot lan bang nut Send; khong them CR/LF vao goi.
  5. Serial Monitor ESP phai hien seq=1, stream=TEMP, bits=224, errors=0.
     Neu da noi RXD, Hercules nhan lai dung goi 48 byte khi sigma=0.
     Dung HEX Enable trong menu chuot phai cua khung du lieu de xem hex.
  6. Thu humd.hex.txt tuong tu: seq=2, stream=HUMD, bits=399, errors=0.
  7. Nhap sigma=0.5 tren Serial Monitor ESP; gui lai goi TEMP bang Hercules.
     Kenh anh xa BPSK (-1/+1), cong nhieu Gauss, quyet dinh lai bit.
     So sanh RX_UART va TX_UART, xem errors/BER. Thu sigma=1 de tang nhieu.
     Header, codebook va bit dem khong doi. Sigma khong phai ti le loi.

LUU Y
  Lenh sigma=... gui vao COM console ESP, khong gui qua UART GPIO16.
  Mac dinh sigma=0.5. Lenh p=... cu chi hien huong dan, khong doi cau hinh.
  Khong gui file transmit_uart.log hoac chuoi ky tu ASCII 010101...
  File .hex.txt chua VAN BAN hex de dan vao o Send co tick HEX.
  File .bin chua byte nhi phan, danh cho chuc nang gui file nguyen byte.
  Moi COM chi duoc mot chuong trinh mo tai mot thoi diem.
  Khong de khoang dung tren 2 giay giua cac phan cua cung mot goi.
