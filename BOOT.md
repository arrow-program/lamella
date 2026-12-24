# 起動の番号と診断 / Start codes

Lamella の起動画面には、段階ごとに番号と色が付いています。どこかで進まなくなると、その番号と理由が画面に出ます。
画面の QR コードを読むと、このページの該当する所が開きます。

*Every step of the Lamella start screen has a code. If a step fails, the screen shows the code, the reason and a QR code that opens this page.*

## 診断の画面

| 見出し | 意味 | そのあと |
| --- | --- | --- |
| `NO PROGRESS at …` | カーネルが10秒進んでいない | 止めてはいません。遅いだけなら、進んだ時点で診断が消えて起動が続きます |
| `STOPPED at …` | カーネルで異常が起きた | そこで止まります |
| `SLOW at …` | プログラムの段階が10秒進んでいない | OS は動いています。Esc でシェルを開けます |

| 行 | 中身 |
| --- | --- |
| Why | 理由 |
| Where | 止まった関数の名前と番地 |
| Called | どこから呼ばれたか（スタックからの推定） |
| System | 版（作った時刻の番号）、使っている面、空きメモリ、ディスクの状態 |
| Try | 試してみること |

| キー | 動き |
| --- | --- |
| R | 起動し直す |
| M | カーネルの文を見る |
| S | 安全な起動（保存した変更を使わずに起動し直す） |
| Q | QR コードを大きく出す |

シリアルにも同じ文が出て、同じキーが使えます。
更新した直後の試し起動で止まったときは、自分で起動し直して前の版へ戻ります（`STOPPED` は15秒後、`NO PROGRESS` は1分後）。

止まった段階はディスクにも書き残します。次に起動したとき `The last start stopped at …` と知らせます。
起動の記録は `startup log` でいつでも見られます。

QR コードに入っているのは、番号・版・止まった番地・関数の名前だけです。ファイルの中身や名前は入りません。

## BIOS（桃色）

<a name="f0"></a>
### F0 Firmware (BIOS)

機械の電源が入ってから、Lamella が動き出すまでの時間です。Lamella からは短くできません。

## ブートローダー（青）

<a name="b0"></a>
### B0 Boot loader

`No usable system on this disk` と出たときは、2つある版のどちらも読めませんでした。

- `status 00`: ディスクは読めましたが、中身が壊れています。インストールし直してください
- それ以外: ディスクが読めません。`status` は BIOS の番号です。仮想マシンならディスクの設定、実物の機械ならディスクとケーブルを確かめてください

<a name="b1"></a>
### B1 Kernel

カーネルの読み込みです。ここで画面が動かなくなったら、BIOS がディスクの返事を待っています。

<a name="b2"></a>
### B2 System files

`/bin` などの一式の読み込みです。いちばん時間がかかる段階です。止まったときの見方は B1 と同じです。

<a name="b3"></a>
### B3 Check the update

更新した直後の1回だけ、新しい版が壊れていないかを確かめます。壊れていれば前の版で起動します。

## カーネル（紫）

<a name="k0"></a>
### K0 Kernel

K1 から K8 のまとめです。

<a name="k1"></a>
### K1 Memory

メモリの用意です。64MB 以上を割り当ててください。

<a name="k2"></a>
### K2 Display

画面の用意です。仮想マシンなら、画面の種類を VGA か virtio-gpu に変えてみてください。

<a name="k3"></a>
### K3 Clock

時計の速さを測ります。タイマーが答えないと進みません。

<a name="k4"></a>
### K4 Disk

ディスクを探して、保存した変更の表を読みます。いまは IDE のディスクだけに対応しています。

<a name="k5"></a>
### K5 System files

読み込んだ一式をメモリに広げます。ここで止まるなら版が壊れている可能性があります。起動するときに Shift を押し続けると、もう片方の版を使います。

<a name="k6"></a>
### K6 Your files

保存した変更を重ねます。S を押すと、保存した変更を使わずに起動します。変更は消えません。

<a name="k7"></a>
### K7 Network card

ネットワークカードの用意です。e1000 か virtio-net に変えるか、外してみてください。

<a name="k8"></a>
### K8 Network address

アドレスをもらうのを裏で待ちます。終わらなくても起動は進みます。

## プログラム（青緑）

<a name="p0"></a>
### P0 Programs

P1 から P7 のまとめです。

<a name="p1"></a>
### P1 /etc/rc

起動するときに動かすコマンドです。進まないときは Esc を押すと、終わらせてシェルを開きます。そのあと `/etc/rc` を直してください。

<a name="p2"></a>
### P2 Update watcher

更新の見張りです。裏で動きます。

<a name="p3"></a>
### P3 Desktop / Shell

最初に開くものです。`startup desktop` か `startup shell`、または設定の Startup で変えられます。デスクトップが開かないときは Esc でシェルを開けます。

<a name="p4"></a><a name="p5"></a><a name="p6"></a><a name="p7"></a>
### P4 Fonts、P5 Server、P6 Wallpaper、P7 Icons

デスクトップの用意です。
