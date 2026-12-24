# Lamella

ブートローダーからカーネル、シェル、コマンドまで自作した、軽い 64bit OS です。
Linux の実行ファイルと、Windows のコンソールアプリ (.exe) を無改造で動かせます。

## インストール

[Releases](https://github.com/arrow-program/lamella/releases) の `lamella-<版>.iso` から起動すると、ディスクに触らずそのまま試せます。
入れるときは `install` と打ち、入れるもの（デスクトップ、フォント、Windows 互換）を選びます。

- **最初の IDE ディスクの中身は全部消えます**（前から Lamella が入っていれば `/home` は残せる）。大事なデータのある PC では使わず、まず仮想マシンで試してください。
- 必要なもの: BIOS で起動する 64bit の PC か仮想マシン、メモリ 64MB、65MB 以上の IDE ディスク。UEFI だけの PC、SATA / NVMe のディスクには未対応です。
- VirtualBox では、種類を Other/Unknown (64-bit)、EFI をオフ、ディスクを IDE コントローラーにつなぎます。
- ISO をそのまま USB メモリに書き込んでも起動するように作ってあります（QEMU で確認。実物の PC では未確認）。

ここから下は、ソースから作って動かす場合の説明です。

## 使い方

| やること | 方法 |
|---|---|
| 起動 | `start.bat` をダブルクリック |
| 新しい版にする | `lamella.upd` を USB メモリに入れて刺す（下の「更新」） |
| VirtualBox の VM を Windows 側から入れ替える | VM を `poweroff` してから `vbox-update.bat`（変えたファイルは残る） |
| VirtualBox で起動 | `vbox.bat` をダブルクリック（初回は VM「Lamella」を作る） |
| 終了 | OS の中で `poweroff`。変えたファイルは数秒で自動的にディスクに残るが、最後の数秒分も確実に残すにはこれを使う |
| デスクトップを開く | `desktop`（大きさを決めるなら `desktop 1280x800`）。左下のロゴ → Back to console で文字画面に戻る |
| 起動したら何を開くか決める | `startup desktop` か `startup shell`、または Settings の Startup。起動画面で Esc を押すと、その回だけシェル |
| コマンド一覧 | `help` |
| Linux アプリを試す | `busybox vi memo.txt`（BusyBox を入れてビルドしたとき） |
| Windows アプリを試す | `/windows/hello.exe` |
| 自分の .exe を入れる | `win/samples/` に C / C++ のソースを置いて `python build.py` |
| 解像度を変える | VirtualBox と virtio-gpu ではウィンドウの大きさに自動で合い、次に開くときも同じ大きさになる。手動なら `display 1024x768`、窓に合わせ直すなら `display auto` か Settings の Fit the window（文字画面へは再起動で戻る） |
| インストール用の ISO を作る | `python build.py --iso`（`build/lamella-<版>.iso`） |
| 作り直す | `python build.py`（変えたファイルは引き継ぐ。`--clean` で初期化） |

必要なもの: Windows、Python 3、MinGW-w64 gcc（MSYS2 の `C:/msys64/mingw64`。別の場所なら環境変数 `MINGW` に bin の場所を書く）。
動かすには QEMU（ふつうにインストールするか `tools/qemu/` に置く）か VirtualBox。最初に `python build.py` を実行する。

## 起動画面

起動の段階を、番号・時間・棒グラフ付きのツリーで表示します。終わった大きな段階は 1 行に閉じます。

- 色は動いているもので分ける。桃は BIOS、青はブートローダー、紫はカーネル、青緑はプログラム、黄は動いている最中
- 10 秒進まなければ、止まった段階・理由・関数の名前と QR コードを出す。番号の意味は [BOOT.md](BOOT.md)
- 前の起動が途中で終わっていれば、次の起動で止まった段階を知らせる
- `startup log` で前の起動の記録、`startup hold on` で起動画面を 3 秒残す

## ファイルの保存

どこに置いたファイルも、変えたら自動でディスクに残ります（手を止めて約 3 秒後、忙しくても約 10 秒ごと）。
電源が突然切れても、最後に保存した時点の状態に戻ります。すぐ残したいときは `sync`。

| 操作 | 方法 |
|---|---|
| 空きと保存のようす | `disk`、`df`、または Settings の Storage |
| 自分が変えた OS のファイルを見る | `disk changes` |
| OS のファイルだけ元に戻す（`/home` は残る） | `disk reset` |
| 変えた内容を使わずに 1 回だけ起動する（安全な起動） | `disk safe`。起動に 2 回続けて失敗したときは自動でこうなる |

- OS のファイルは読み取り専用の元のまま残し、変えた分だけを別の場所に重ねている。だから、いつでも元に戻せる。
- ファイルは使う分だけディスクから読み、メモリが足りなくなれば返す。
- 0.3 までの `/home` は、更新して最初の起動が終わったところで新しい形に移る。0.3 に戻しても、0.3 用の `/home` は別に残っている。
- PC 側からは `python tools/lamfs.py` で、ディスクの検査とファイルの取り出しができる。

## デスクトップ

![デスクトップ](screenshot.png)

X11 も Wayland も使わず、画面サーバーからアプリまで自作です。

| 操作 | 方法 |
|---|---|
| 窓を動かす・大きさを変える | 上の帯を引く（窓のどこでも Alt を押しながら引ける）/ 端を引く |
| 最大化・左右半分 | 帯を二度押し、または画面の上・左・右の端まで引く。Win + ↑ ← →、戻すのは Win + ↓ |
| 切り替え・閉じる | Alt + Tab / Alt + F4 |
| メニュー | 左下のロゴか Win キー。何もない所の右クリックでも出る |
| すぐ開く | Win + E（Files）、Win + R（Terminal）、Win + I（Settings）、Win + D（全部隠す） |
| 端末をさかのぼる | ホイールか Shift + PageUp |
| 文字の見た目 | Settings の Appearance。Dots（一番軽い）/ Smooth（なめらか）/ ClearType（液晶の赤緑青を使う方式）。Advanced をオンにすると出る |
| 色 | Settings の Appearance。Blue（最初はこれ）/ Teal |
| 見やすくする | Settings の Accessibility。High contrast（黒地に明るい文字）、Large pointer（2 倍のポインター） |

Settings は左の一覧でジャンルを選びます（Display、Appearance、Accessibility、Keyboard、Network、Storage、Update、About）。
左下の Advanced をオンにすると、詳しい項目も出ます。`settings update` のように、ページを決めて開くこともできます。
Settings の中はキーボードだけでも使えます。Tab と矢印で移り（→ でページの中へ、← で一覧へ）、Enter か Space で選びます。

- アイコンは `assets/icons/` に PNG（背景が透明の正方形、64x64 以上）を置いて `python build.py` で差し替わる。
  名前は `files` `terminal` `settings` `document` `app` `console` `restart` `power` `logo`。無いものは自前の絵になる。
- 色は [user/gui.c](user/gui.c) の表 `themes` だけにある。役割の名前（`acc` = 基調色、`on` = その上の文字 など）は `user/gui.h`。
  変えたら `python tests/theme.py` で文字の読みやすさ（明暗の比 4.5 以上）を確かめる。
- `python build.py --no-desktop` でデスクトップなし、`--no-fonts` でフォントなし（ドット文字だけ）の版になる。
- フォントは Noto Sans JP と DejaVu Sans Mono から必要な文字だけを取り出したもの。利用条件は `assets/fonts/`。

## 更新

ネットワークにつながっていれば、`update` と打つか、Settings の Update → Check online だけです。GitHub の Releases から直接受け取ります。
USB メモリで入れるときは次のようにします。

1. `lamella.upd`（Releases のもの、ISO の中の `LAMELLA.UPD`、または自分で作った `build/lamella.upd`）を USB メモリ（FAT32 か exFAT）のいちばん上のフォルダーに入れる。
2. 動いている Lamella に刺す。デスクトップなら更新画面が出る。文字画面なら `update` と打つ。
3. 入れ終わったら再起動する。

OS 本体は 2 か所にあり、更新は動いていない方へ書く。途中で電源が切れても、今の版はそのまま動く。
新しい版が起動しきらなければ、次の起動で自動的に前の版へ戻る。

| 操作 | 方法 |
|---|---|
| 今の版ともう片方の版を見る | `update --status` |
| 前の版に戻す | `update --rollback` のあと `reboot` |
| 1 回だけもう片方で起動する | 起動時に Shift を押し続ける |

- 仮想マシンでは `python tools/usbimg.py` で作った `build/usb-update.img` を USB のディスクとしてつなぐ。`lamella.upd` を 2 台目の IDE ディスクとしてつないでもよい。
- 配布するファイルには署名（Ed25519）が付いている。ネットからは、正しい署名のものしか入らない。USB メモリの署名がないファイルは、そう表示してから入れるか聞く。
- 相手のサーバーが本物かは調べない（TLS の証明書は見ない）。偽のサーバーにつながっても、署名が合わないので偽物は入らない。
- 取りに行くのは、自分で `update` や Check online を選んだときだけ。勝手には通信しない。
- 自分で作った版を配るときは、`python tools/sign.py keygen 鍵ファイル` で鍵を作り、公開の鍵と置き場所を `rootfs/etc/update.conf` に書いてビルドし、`python tools/sign.py sign 鍵ファイル build/lamella.upd` で署名する（環境変数 `LAMELLA_KEY` に鍵ファイルを書いてビルドすれば、ISO の中身も含めて自動で署名される）。鍵ファイルは誰にも渡さない。
- 版の番号は `VERSION`、更新画面に出る説明は `NEWS` に書く。

## ネットワーク

![通信を見るアプリ](network.png)

起動すると自動で住所をもらいます（DHCP）。使えるカードは Intel e1000 系と virtio-net です。無線 LAN には未対応です。

| 操作 | 方法 |
|---|---|
| 状態を見る | `net` |
| つながるか試す | `ping github.com` |
| 自分で住所を決める | `net static 192.168.1.20 255.255.255.0 192.168.1.1 192.168.1.1`（再起動で自動に戻る） |
| 切る・つなぎ直す | `net off` / `net dhcp` |
| 通信を目で見る | メニューの Network |

- Linux のプログラムからも使えます（BusyBox の `wget` など。TCP・UDP・ICMP の IPv4 だけ）。
- **外からの接続は受け付けません。** 待ち受ける機能がないので、断る返事だけを返します。
- Network アプリが見るのは、相手・大きさ・向きだけです。通信の中身は記録しません。

## しくみ

```
 Windows の .exe        Linux の ELF        自作のシェル・コマンド
       |                     |                      |
   winrun (Win32 API を翻訳)  |                      |
       +---------------------+----------------------+
                 Linux x86-64 互換システムコール
          Lamella カーネル (メモリ / プロセス / ファイル / 端末)
```

| 場所 | 内容 |
|---|---|
| `boot/` | BIOS 用ブートローダー（2 段）。2 つある OS 本体のどちらを使うかを決める |
| `kernel/mm.c` | 物理メモリ、ページング、書き込み時コピー |
| `kernel/proc.c` | スケジューラ、fork / exec / wait、シグナル、スレッド |
| `kernel/fs.c` | メモリ上のファイルツリー、`/proc`、パイプ |
| `kernel/disk.c` | ディスクへの保存と、使う分だけの読み込み |
| `kernel/gfx.c` | 画面カード（VGA 文字、bochs-display、virtio-gpu）と差分描画 |
| `kernel/vt.c` | 文字画面の中身（デスクトップの端末も同じコードを使う） |
| `kernel/input.c` | `/dev/input`（キーボードとマウス） |
| `kernel/splash.c` | 起動画面、段階の記録、固まったときの診断、QR コード |
| `kernel/dev.c` | 端末、仮想端末、シリアル、キーボード（JIS / US）、ディスク |
| `kernel/usb.c` | USB 3 コントローラー (xHCI) と USB メモリ |
| `kernel/update.c` | OS 本体の 2 つの置き場所と起動の記録 |
| `kernel/nic.c` | ネットワークカード (e1000、virtio-net) |
| `kernel/net.c` | ARP・IPv4・ICMP・UDP・TCP・DHCP とソケット |
| `kernel/rand.c` | 乱数 (ChaCha20) |
| `kernel/syscall.c` | Linux と同じ番号のシステムコール |
| `user/` | init、シェル `sh`、全コマンド入りの `kbox` |
| `user/desktop.c` | 画面サーバーとウィンドウ管理 |
| `user/gui.c` `user/font.c` | アプリとの通信、部品、TrueType の描画 |
| `user/apps.c` | Terminal、Files |
| `user/settings.c` | 設定と更新の画面 |
| `user/upd.c` | 更新ファイルを FAT / exFAT から探して入れる |
| `user/crypto.c` `user/tls.c` | 暗号の部品と TLS 1.3 |
| `user/net.c` | 名前引き、HTTP、ネットからの更新、`net`、`ping` |
| `user/traffic.c` | 通信を見るアプリ |
| `win/winrun.c` | .exe / .dll の読み込みと Windows API |
| `win/seh.h` | Windows の例外処理（C++ の throw / catch） |

## テスト

```
python build.py --test && python tests/run.py     # 互換性・負荷
python tests/boot.py                              # 起動画面と、固まる・落ちる段階の診断 (要 Pillow・qrcode)
python tests/persist.py                           # 保存・キーボード・エディタ
python tests/disk.py                              # ディスク: 電源断、でたらめな操作、満杯、0.3 からの引っ越し
python tests/utm.py                               # 画面カードごとの表示
python tests/vbox.py                              # VirtualBox での起動・画面・保存
python tests/resize.py                            # ウィンドウの大きさへの追従
python tests/desktop.py                           # デスクトップの操作・設定・文字・でたらめ操作
python tests/update.py                            # 更新: 電源断、固まる版、壊れたファイル、USB メモリの形式
python tests/updategui.py                         # 更新画面と VirtualBox の USB
python tests/iso.py                               # インストール用 ISO（先に python build.py --iso）
python tests/crypto.py                            # 暗号の部品を、公式の例と別の実装に突き合わせる (要 cryptography)
python tests/net.py                               # ネットワーク: 意地悪な回線、でたらめなパケット、DHCP
python tests/netupd.py                            # ネットからの更新: 切断、改ざん、違う鍵 (要 openssl)
python tests/traffic.py                           # 通信を見るアプリ
python tests/theme.py                             # 色の決まり（明暗の比、直書きの色）
python tests/vboxdesk.py                          # VirtualBox でのデスクトップとマウス
```

`extra/` に置いた .exe / .dll は `--test` のときだけイメージに入ります。
`/extra/` を使う Windows テストには、MSYS2 の `zstd.exe` `as.exe` `ld.exe` と関連 DLL、`libkernel32.a`、`a.s` が必要です。

今後の方針と作る順番は [ROADMAP.md](ROADMAP.md) にあります。

## まだできないこと

- SATA / NVMe などのディスク（起動はできるがファイルを保存できない。IDE を使う）
- UEFI 起動
- USB メモリ以外の USB 機器（USB キーボードなど）、USB ハブ、USB 2 だけの古い機械。UTM では USB サポートをオンにするとキーボードが USB になって使えなくなるので、更新は 2 台目の IDE ディスクで渡す
- 外からの接続の受け付け（サーバー）、IPv6、無線 LAN、音、ウィンドウを出す Windows / Linux アプリ（コンソールアプリはデスクトップの端末で動く）
- 32bit アプリ、.NET アプリ、未実装の Windows API を使うアプリ（関数名を表示して終了する）
- 日本語の入力と、端末・文字画面での日本語表示（`?` になる）。Files などの画面では JIS 第 1 水準の漢字まで表示できる
- Files でのコピー・移動・削除・名前の変更（端末の `cp` `mv` `rm` を使う）
- ユーザー権限（常に root）、複数 CPU、4GB を超えるメモリ
- 実機での起動は未確認（QEMU だけで確認。BIOS 起動のみで UEFI 非対応）

## 入っていないもの

次のものは他の人が作ったものなので、このリポジトリには入れていません。無くてもビルドと起動はできます。

- `tools/qemu/` : QEMU 本体
- `tools/busybox/bin/busybox.static` : Linux 互換の確認に使う BusyBox (GPLv2)。置くと `/linux/busybox` に入る
- `extra/` : Windows 互換の試験に使う MSYS2 のプログラム

`assets/fonts/` のフォントは元の利用条件のままです（`assets/fonts/README.txt`）。

## ライセンス

MIT（[LICENSE](LICENSE)）。`assets/fonts/` のフォントだけは元の条件（SIL OFL 1.1 と DejaVu のライセンス）です。
