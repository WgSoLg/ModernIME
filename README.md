# ModernIME

**官方网站：[了解 ModernIME 与下载安装](https://wgsolg.github.io/ModernIME/)** · [GitHub Releases](https://github.com/WgSoLg/ModernIME/releases/latest)

ModernIME 是一个面向 Linux 桌面的 Fcitx5 中文输入法，提供全拼/简拼、小鹤与自然码双拼、可配置模糊音、本地用户学习、个人词典与快捷短语、临时英文、候选置顶、拆字查字、离线计算器、符号搜索与收藏、剪贴板历史与收藏，以及独立 GTK3 设置客户端。X11 使用自绘候选栏，Wayland 通过 Fcitx5 连接应用或桌面候选面板。功能和兼容性的实际验证范围见下文及项目验收记录。

## 快速安装与发行包下载

ModernIME 推荐在下列已支持的系统使用 **签名 APT / DNF 软件源**，方便后续升级；也提供 **GitHub Releases 安装包直接下载**与 **源码一键构建安装**。Ubuntu / Debian 与 openEuler 的版本、架构和依赖边界见下表，其他发行版请按源码构建说明准备依赖。

### 方式一：软件源安装与预编译安装包

按下方说明配置对应系统的软件源，或进入 [GitHub Releases 页面](https://github.com/WgSoLg/ModernIME/releases) 下载适合您系统架构的安装包。已有脚本安装请先[迁移安装渠道](#install-channel-migration)，避免跨渠道覆盖。

#### 平台与资产兼容矩阵

| 资产文件名 / 仓库渠道 | 适配发行版与代号 | 架构 | 最低系统要求与支持边界 |
|---|---|---|---|
| `modernime_0.2.26_{amd64,arm64}_ubuntu26.04.deb` | Ubuntu 26.04 LTS (`resolute`) | `amd64`, `arm64` | Ubuntu 26.04 原生构建，依赖由 APT 解析 |
| `modernime_0.2.26_{amd64,arm64}_ubuntu24.04.deb` | Ubuntu 24.04 LTS (`noble`) | `amd64`, `arm64` | glibc ≥ 2.39, Fcitx5 ≥ 5.1.7, LibIME ≥ 1.1.5 |
| `modernime_0.2.26_{amd64,arm64}_debian13.deb` | Debian 13 (`trixie`) | `amd64`, `arm64` | glibc ≥ 2.40, Fcitx5 ≥ 5.1.12, LibIME ≥ 1.1.10 |
| `modernime_0.2.26_{amd64,arm64}_debian12.deb` | Debian 12 (`bookworm`) | `amd64`, `arm64` | glibc ≥ 2.36, Fcitx5 ≥ 5.0.21, LibIME ≥ 1.0.16 |
| `modernime-0.2.26-1.fc42.{x86_64,aarch64}.rpm` | Fedora 42 (`fc42`) | `x86_64`, `aarch64` | glibc ≥ 2.41, Fcitx5 ≥ 5.1.12, LibIME ≥ 1.1.10 |
| `modernime-0.2.26-1.fc41.{x86_64,aarch64}.rpm` | Fedora 41 (`fc41`) | `x86_64`, `aarch64` | glibc ≥ 2.40, Fcitx5 ≥ 5.1.x, LibIME ≥ 1.1.x |
| `modernime-0.2.26-1.oe24.{x86_64,aarch64}.rpm` | openEuler 24.09 (`oe2409` 官方验证)<br>openEuler 24.03 SP4（需配置 24.09 EPOL 扩展源） | `x86_64`, `aarch64` | glibc ≥ 2.38, Fcitx5 ≥ 5.0.14 (EPOL), LibIME ≥ 1.0.11 |
| `modernime-0.2.26-1-x86_64.pkg.tar.zst` | Arch Linux / Manjaro / EndeavourOS | `x86_64`（ARM64 附 `PKGBUILD`） | Fcitx5 ≥ 5.0.14, LibIME ≥ 1.0.11, GTK3 ≥ 3.24 |
| `modernime-0.2.26-linux-{x86_64,aarch64}.tar.gz` | Linux 便携免编译包 | `x86_64`, `aarch64` | glibc ≥ 2.34, libstdc++ ≥ 3.4.30, Fcitx5 |
| 源码构建 (`./install.sh`) | 任意 Linux (含 RISC-V 等) | 全架构 | C++20, CMake ≥ 3.24, GCC ≥ 10, Fcitx5-devel |

> 所有 GitHub Releases 二进制资产均通过 `SHA256SUMS.txt` 及其独立 GPG 签名 `SHA256SUMS.txt.sig` 校验；APT / DNF / Pacman 软件源配置与签名公钥托管于官方网站软件源目录。

#### 1. Ubuntu / Debian 系统（APT 软件源升级与 `.deb` 包）

**方式 A：配置签名 APT 仓库（推荐，支持 `apt upgrade` 持续升级与版本回退）**

ModernIME 采用符合现代 Debian 安全规范的 **Deb822 `.sources` 格式**与独立 `Signed-By` 密钥环（不使用已废弃的 `apt-key` 或全局信任锚），提供 **Ubuntu 24.04 (`noble`) / 26.04 (`resolute`)**、**Debian 13 (`trixie`)**、**Debian 12 (`bookworm`)** 的 `amd64` 与 `arm64` 双架构预编译软件源；仓库提供持久化签名密钥指纹核验与双密钥平滑轮换机制（详见 [`packaging/keys/README.md`](packaging/keys/README.md)）：

```bash
# 1. 下载并核验独立 GPG 签名密钥环（二进制 OpenPGP 格式，仅授权给 ModernIME 源）
sudo install -d -m 0755 /usr/share/keyrings
curl -fsSL https://wgsolg.github.io/ModernIME/apt/modernime-archive-keyring.gpg \
    | sudo tee /usr/share/keyrings/modernime-archive-keyring.gpg >/dev/null
sudo chmod 0644 /usr/share/keyrings/modernime-archive-keyring.gpg

# 首次安装建议核对公钥指纹（与官方网站软件源中的 KEY-FINGERPRINTS.txt 比对）：
gpg --show-keys --with-fingerprint /usr/share/keyrings/modernime-archive-keyring.gpg
curl -fsSL https://wgsolg.github.io/ModernIME/apt/KEY-FINGERPRINTS.txt

# 2. 写入 Deb822 仓库配置（自动匹配 Ubuntu 24.04 noble / 26.04 resolute / Debian 13 trixie / Debian 12 bookworm）
SUITE="$(. /etc/os-release && echo "${VERSION_CODENAME:-}")"
case "${SUITE}" in
  noble|resolute|trixie|bookworm) ;;
  *) echo "当前发行版代号 (${SUITE}) 不在预编译 APT 仓库支持范围内，请改用便携包或源码构建 ./install.sh" >&2 ;;
esac
sudo tee /etc/apt/sources.list.d/modernime.sources >/dev/null <<EOF
Types: deb
URIs: https://wgsolg.github.io/ModernIME/apt
Suites: ${SUITE}
Components: main
Architectures: amd64 arm64
Signed-By: /usr/share/keyrings/modernime-archive-keyring.gpg
EOF

# 3. （可选）配置 APT Pinning 优先级
sudo tee /etc/apt/preferences.d/99-modernime.pref >/dev/null <<'EOF'
Package: modernime
Pin: release o=ModernIME,l=ModernIME APT Repository
Pin-Priority: 700
EOF

# 4. 安装与日常升级（升级前自动触发事务级 SQLite WAL 与 LMDB 备份校验）
sudo apt update
sudo apt install -y modernime
# 终端中刷新软件源并仅升级 ModernIME（客户端检查官方版本无需管理员授权）：
sudo apt update && sudo apt install --only-upgrade -y modernime

# 5. 版本回退（在线源保留历史版本，支持指定版本回退）
apt-cache madison modernime
sudo apt install -y --allow-downgrades modernime=0.1.9

# 6. 密钥轮换更新（若项目发布密钥轮换公告，重新拉取合并公钥环即可无缝过渡）
curl -fsSL https://wgsolg.github.io/ModernIME/apt/modernime-archive-keyring.gpg \
    | sudo tee /usr/share/keyrings/modernime-archive-keyring.gpg >/dev/null

# 7. 移除 APT 仓库与签名密钥环
sudo rm -f /etc/apt/sources.list.d/modernime.sources \
           /etc/apt/preferences.d/99-modernime.pref \
           /usr/share/keyrings/modernime-archive-keyring.gpg
sudo apt update
```

**方式 B：离线安装单文件 `.deb` 包**
```bash
# 选择与当前发行版和架构匹配的 .deb 包（如 *_amd64_ubuntu24.04.deb / *_arm64_debian13.deb）：
sudo dpkg -i modernime_*_<arch>_<distro>.deb
# 若系统提示缺失运行库依赖，一键自动修复补全：
sudo apt-get install -f
```

#### 2. Fedora 与 openEuler 系统（DNF/RPM 仓库升级与 `.rpm` 包，支持 `x86_64` 与 `aarch64`）

> [!NOTE]
> **Fedora 与 openEuler 依赖说明**：
> - **Fedora 41 / 42 (`x86_64` / `aarch64`)**：官方仓库原生包含 `fcitx5` 与 `libime`，直接添加仓库配置即可安装。
> - **openEuler 24.09 (`x86_64` / `aarch64`)**：官方验证目标版本。系统自带 EPOL 扩展源原生提供 `fcitx5`（5.1.10+）与 `libime`（1.1.8+），直接启用 EPOL 源即可使用 DNF 仓库在线安装与升级：
>   ```bash
>   sudo dnf config-manager --set-enabled EPOL || true
>   ```
> - **openEuler 24.03 LTS-SP4**：官方默认 OS/EPOL 仓库未内置 `fcitx5` 与 `libime`。若在 24.03 上安装，需额外引入 24.09 EPOL 扩展源并**使用 `includepkgs` 进行精确限定**（仅拉取输入法依赖组件，保留 GPG 校验）：
>   ```bash
>   sudo tee /etc/yum.repos.d/openEuler-24.09-epol.repo << 'EOF'
>   [openEuler-24.09-epol]
>   name=openEuler 24.09 EPOL for Fcitx5
>   baseurl=https://repo.openeuler.org/openEuler-24.09/EPOL/main/$basearch/
>   enabled=1
>   gpgcheck=1
>   gpgkey=https://repo.openeuler.org/openEuler-24.09/OS/$basearch/RPM-GPG-KEY-openEuler
>   priority=99
>   includepkgs=fcitx5*,libime*,xcb-imdkit*
>   EOF
>   sudo dnf makecache --refresh
>   ```
> - 其他 RPM 发行版请使用 `./scripts/package_rpm.sh` 本地构建 RPM 或运行 `./install.sh` 从源码构建。

**方式 A：配置签名 DNF 仓库（推荐，支持 `dnf upgrade` 持续升级）**
```bash
# 1a. Fedora 41 / 42 写入双签名校验 .repo 配置：
FEDORA_VER="$(. /etc/os-release && echo "${VERSION_ID}")"
sudo tee "/etc/yum.repos.d/modernime-fedora-${FEDORA_VER}.repo" >/dev/null <<EOF
[modernime-fedora-${FEDORA_VER}]
name=ModernIME Repository for Fedora ${FEDORA_VER} (\$basearch)
baseurl=https://wgsolg.github.io/ModernIME/rpm/fc${FEDORA_VER}/\$basearch
enabled=1
gpgcheck=1
repo_gpgcheck=1
gpgkey=https://wgsolg.github.io/ModernIME/rpm/RPM-GPG-KEY-modernime
metadata_expire=6h
EOF

# 1b. 或 openEuler 24.09 写入 /etc/yum.repos.d/modernime-openeuler-24.09.repo：
sudo tee /etc/yum.repos.d/modernime-openeuler-24.09.repo >/dev/null <<'EOF'
[modernime-openeuler-24.09]
name=ModernIME Repository for openEuler 24.09 ($basearch)
baseurl=https://wgsolg.github.io/ModernIME/rpm/oe2409/$basearch
enabled=1
gpgcheck=1
repo_gpgcheck=1
gpgkey=https://wgsolg.github.io/ModernIME/rpm/RPM-GPG-KEY-modernime
metadata_expire=6h
EOF

# 2. 刷新元数据缓存并安装 / 升级 ModernIME（首次将提示确认导入 GPG 公钥，指纹可通过 KEY-FINGERPRINTS.txt 核验）
sudo dnf makecache --refresh
sudo dnf install -y modernime
# 后续升级：
sudo dnf upgrade --refresh -y modernime

# 3. 版本回退与移除 DNF 仓库
sudo dnf downgrade -y modernime
sudo rm -f /etc/yum.repos.d/modernime-openeuler-24.09.repo /etc/yum.repos.d/modernime-fedora-*.repo
sudo dnf clean all
```

**方式 B：离线安装本地 `.rpm` 包（已内置 OpenPGP 包签名）**
```bash
# 导入签名公钥后通过 dnf 安装本地已签名 RPM（自动从已配置仓库解析并补齐依赖）：
sudo rpm --import https://wgsolg.github.io/ModernIME/rpm/RPM-GPG-KEY-modernime
sudo dnf install -y ./modernime-*.rpm
```

#### 3. Arch Linux / Manjaro 系统（Pacman 签名仓库与 `PKGBUILD`）

```bash
# 1. 导入并本地信任签名公钥（可在 KEY-FINGERPRINTS.txt 核对指纹）
curl -fsSL https://wgsolg.github.io/ModernIME/arch/modernime-arch-keyring.asc \
  | sudo pacman-key --add -
sudo pacman-key --lsign-key "$(curl -fsSL https://wgsolg.github.io/ModernIME/arch/KEY-FINGERPRINTS.txt | awk '/^Fingerprint:/{print $2; exit}')"

# 2. 在 /etc/pacman.conf 末尾加入签名仓库（当前提供 x86_64 预编译包）
sudo tee -a /etc/pacman.conf >/dev/null <<'EOF'

[modernime]
SigLevel = Required DatabaseRequired
Server = https://wgsolg.github.io/ModernIME/arch/$arch
EOF

# 3. 同步并安装 / 升级
sudo pacman -Sy modernime
# 或直接安装 GitHub Releases 下载的包：
# sudo pacman -U ./modernime-*-x86_64.pkg.tar.zst

# 4. Arch ARM (aarch64) 或本地打包可使用仓库内 packaging/arch/PKGBUILD：
# ./scripts/package_arch.sh
```

<a id="install-channel-migration"></a>

#### 3.5 安装渠道隔离与可控迁移（`script` ↔ `deb`/`rpm`/`pacman`）

ModernIME 严格区分脚本/源码安装（`channel=script`）与系统发行包安装（`channel=deb` / `channel=rpm` / `channel=pacman`），默认禁止跨渠道直接覆盖，并提供 `modernime-migrate-channel` 与 `modernime-data-guard` 工具完成安全迁移：

```bash
# 1. 检查当前安装来源、manifest、文件归属与版本
modernime-migrate-channel --check

# 2. 从 ~/.local 脚本安装平滑迁移至 Ubuntu/Debian APT 系统包（自动备份并校验；失败时回退程序，保留迁移期间的用户数据）
modernime-migrate-channel --from-prefix "$HOME/.local" --to-channel deb --package-cmd "sudo apt install -y modernime"

# 3. 从脚本安装平滑迁移至 openEuler/Fedora DNF 系统包
modernime-migrate-channel --from-prefix "$HOME/.local" --to-channel rpm --package-cmd "sudo dnf install -y modernime"

# 4. 从脚本安装平滑迁移至 Arch/Manjaro Pacman 系统包
modernime-migrate-channel --from-prefix "$HOME/.local" --to-channel pacman --package-cmd "sudo pacman -S --noconfirm modernime"
```

迁移失败不会自动恢复旧学习、词典或设置。期间新建或修改的外部会话配置也会保留，并在回退日志中提示；备份仍可用于主动恢复。

#### 4. Linux 便携归档（`.tar.gz` 免编译包，`x86_64` 与 `aarch64`，要求 glibc ≥ 2.34）
```bash
# 解压预编译便携包（按需选择 linux-x86_64 或 linux-aarch64）
tar -zxvf modernime-*-linux-*.tar.gz
cd modernime-*-linux-*

# 用户级一键安装至 ~/.local（推荐，无需 root 权限）
./install.sh

# 或系统级安装至 /usr（支持参数传参或环境变量）：
sudo ./install.sh /usr
# 等价于：sudo MODERNIME_PREFIX=/usr ./install.sh
```

归档包含 `install.sh` 和 `uninstall.sh`，与源码安装共享环境集成、安装清单及用户修改保护。安装无需 CMake 或编译器，默认离线；支持 `MODERNIME_PREFIX`、`MODERNIME_CONFIG_HOME`、`MODERNIME_DESKTOP_DIR` 和 `MODERNIME_SKIP_FCITX_RESTART`。卸载时使用安装所选的前缀，例如 `MODERNIME_PREFIX="$HOME/.local/modernime" ./uninstall.sh`。如果从 `/tmp` 或 `/var/tmp` 解压目录运行，必须显式指定 `MODERNIME_PREFIX`。三份内置词典会通过 `XDG_DATA_DIRS` 在安装前缀下定位。

---

### 方式二：从源码一键构建安装

如果您希望从最新源代码自行编译构建，请根据您的发行版准备依赖：

#### Ubuntu / Debian 构建依赖准备
```bash
sudo apt update
sudo apt install \
    build-essential cmake git pkg-config python3 coreutils util-linux ca-certificates libc-bin \
    libsqlite3-dev liblmdb-dev libboost-dev \
    libgtest-dev libbenchmark-dev dbus-daemon \
    libfcitx5core-dev libfcitx5utils-dev fcitx5-modules-dev fcitx5 \
    libimecore-dev libimepinyin-dev libime-bin \
    libgtk-3-dev libpango1.0-dev libayatana-appindicator3-dev
```

设置客户端要求 GTK 3.24 或更新版本。候选字体使用系统原生对话框，默认筛选支持常用中文的字体，可搜索名称或取消筛选查看全部字体。

客户端在现有八个模块中提供学习记录搜索与逐词管理、离线词库包导入/启停、混合词输入键、内置笔画/部件筛选、按应用诊断及本地备份恢复。数据管理通过活动输入法的异步管理接口立即执行；备份默认排除剪贴板，恢复前先比较差异并选择组件，未保存草稿需先处理。词库包保存后由引擎后台加载。

#### openEuler / RHEL / Fedora 构建依赖准备
```bash
# 1. openEuler 用户请确保已启用 EPOL 扩展源（openEuler 24.03 SP4 请先配置上方包含 includepkgs 的 24.09 EPOL 隔离源）：
sudo dnf config-manager --set-enabled EPOL || true

# 2. 安装构建依赖（openEuler 安装 libappindicator-gtk3-devel；Fedora 安装 libayatana-appindicator-gtk3-devel）：
sudo dnf install -y \
    gcc gcc-c++ cmake make git pkgconf-pkg-config python3 coreutils util-linux ca-certificates /usr/bin/ldd \
    sqlite-devel lmdb-devel boost-devel \
    gtest-devel google-benchmark-devel \
    fcitx5-devel libime libime-devel \
    gtk3-devel pango-devel cairo-devel rpm-build \
    libappindicator-gtk3-devel
```

#### Arch Linux / Manjaro 构建依赖准备
```bash
sudo pacman -S --needed \
    base-devel cmake git pkgconf boost python ca-certificates \
    fcitx5 libime gtk3 pango cairo sqlite lmdb libayatana-appindicator
```

#### 执行一键安装

安装与数据备份工具需要 Python 3.10 或更高版本；会话启动使用 `coreutils` 的 `timeout` 限制远程状态查询时间。客户端在线更新使用 Python SSL 与 `ca-certificates` 验证 HTTPS，使用 glibc 的 `ldd` 检查便携包运行库。CMake 会检查这些工具，正常安装仍为离线流程。
```bash
# 克隆仓库 (推荐 HTTPS)
git clone https://github.com/WgSoLg/ModernIME.git
# 或使用 SSH:
# git clone git@github.com:WgSoLg/ModernIME.git
cd ModernIME

# 执行自动安装脚本（默认安装到 ~/.local）
./install.sh

# 系统级安装至 /usr：
# sudo ./install.sh /usr
```

---

### 开发者一键打包工具

项目在 `scripts/` 目录下提供了标准化的本地打包脚本，可在对应系统环境中直接输出规范安装包至 `dist/` 目录：

- **打包 Debian/Ubuntu `.deb`**：运行 `./scripts/package_deb.sh`
- **打包 openEuler/Fedora `.rpm`**：运行 `./scripts/package_rpm.sh`
- **打包 Arch Linux `.pkg.tar.zst`**：运行 `./scripts/package_arch.sh`
- **打包通用便携归档 `.tar.gz`**：运行 `./scripts/package_tarball.sh`

同时项目配置了 GitHub Actions 自动化工作流（`.github/workflows/release.yml`），每次推送版本标签（如 `v0.2.14`）或在 Actions 页面手动触发时，均会在 Ubuntu（`amd64`/`arm64`）、Debian（12/13）、Fedora（41/42）、openEuler（24.09）和 Arch Linux 真实环境中自动完成全平台编译、打包、签名并发布至 GitHub Releases 与 GitHub Pages 软件源。


`install.sh` 会自动完成配置、编译、测试和安装，并且会：

- 安装 Fcitx5 输入法插件和候选栏 UI（自适应 Debian/Ubuntu `lib` 与 openEuler/Fedora `lib64` 路径）；
- 安装离线扩展拼音词典（成语、IT、医学、法律、地名等类别）；
- 安装采用中性浅色设计的 `modernime-settings` 设置客户端；
- 安装桌面菜单入口 `modernime-settings.desktop`；
- 在当前桌面目录生成 `modernime-settings.desktop` 快捷方式；
- 自动写入 `~/.config/environment.d/90-modernime.conf` 与 `~/.xprofile`（兼容 LightDM/UKUI/X11 会话）；
- 在检测到可用的图形和 DBus 会话时尝试重载并激活 ModernIME。

### 常用安装选项与逃生开关

```bash
# 1. 系统级安装至 /usr：
sudo ./install.sh /usr

# 2. 环境受限或跳过测试直接安装（逃生开关）：
MODERNIME_SKIP_TESTS=1 ./install.sh

# 3. 跳过 Fcitx5 自动重启：
MODERNIME_SKIP_FCITX_RESTART=1 ./install.sh

# 4. 源码安装默认启用 Release 优化；需要调试时显式选择：
MODERNIME_BUILD_TYPE=Debug ./install.sh
```

### 桌面会话与环境变量适配（LightDM / UKUI / X11）

`install.sh` 会自动将环境变量写入 `~/.config/environment.d/` 并同步注入 `~/.xprofile`。若您使用的是 LightDM、UKUI、XFCE 或其他非 systemd-user 托管的 X11 会话，请确保以下会话变量生效：

```bash
export GTK_IM_MODULE=fcitx
export QT_IM_MODULE=fcitx
export XMODIFIERS=@im=fcitx
export SDL_IM_MODULE=fcitx
# RPM 64位系统:
export FCITX_ADDON_DIRS="$HOME/.local/lib64/fcitx5:/usr/lib64/fcitx5"
# Debian/Ubuntu 64位系统:
# export FCITX_ADDON_DIRS="$HOME/.local/lib/fcitx5:/usr/lib/x86_64-linux-gnu/fcitx5"
```

## 启动设置客户端

安装后可以从应用菜单或桌面快捷方式启动，也可以直接运行命令行启动：

```bash
~/.local/bin/modernime-settings

# 常用快捷参数（直接打开指定页面）：
~/.local/bin/modernime-settings --overview     # 或 -o
~/.local/bin/modernime-settings --input        # 或 -i
~/.local/bin/modernime-settings --candidates   # 或 -k
~/.local/bin/modernime-settings --dictionary   # 或 -d
~/.local/bin/modernime-settings --clipboard    # 或 -c
~/.local/bin/modernime-settings --learning     # 或 -l
~/.local/bin/modernime-settings --updates      # 或 -u
~/.local/bin/modernime-settings --diagnostics  # 或 --status

# 通用页面参数（支持规范页面名及其中英文别名）：
~/.local/bin/modernime-settings --page candidates
~/.local/bin/modernime-settings --page clip

# 支持子项锚定（如打开个人词典页并聚焦导入功能）：
~/.local/bin/modernime-settings --page dictionary --target dictionary-import

# 单实例与 DBus 通信说明：
# 若已有设置客户端实例在运行，后续命令行调用会通过独立会话 DBus 自动唤起已有窗口并切换到目标页面，不产生多实例弹窗冲突。
# 若传入未知的页面名称，命令行会输出明确诊断并返回非零退出码。
```

设置客户端和输入法插件在同一个仓库中，会随 `./install.sh` 一起构建和安装。若 `~/.local/bin` 不在 `PATH` 中，请使用上面的绝对路径。桌面菜单文件位于：

```text
~/.local/share/applications/modernime-settings.desktop
```

桌面快捷方式会放在系统报告的桌面目录；如果系统没有配置该目录，则使用 `~/Desktop`，中文桌面则兼容 `~/桌面`。

### 设置客户端布局与操作

左侧有七个入口：「输入」「外观」「快捷键」「词库与短语」「剪贴板」「维护」「关于与更新」。拼音与学习开关在「输入」，学习记录和个人词条在「词库与短语」；旧 CLI 页面名仍可用。常规设置改好会自动保存，词条和短语编辑按各自页面按钮确认。输入法正在运行时，设置窗口会区分「已应用」和「已保存」。

标题、设置项与说明文字采用分层字号和字重，导航与底栏保持一致的留白。候选栏使用轻边框、柔和阴影和清晰的选中态，未选中序号弱化显示，便于快速辨认候选正文；外观预览与实际候选栏共用绘制实现。

在「外观」里可以选素笺、宣纸、青瓷、松烟四种皮肤，设置窗口也可以跟随系统深浅色。新安装时，候选栏默认随界面一起换色；打开「候选栏单独配色」，两处就能分开选。旧配置原本分开设置的，升级后不会被强制绑定。皮肤只改变外观，不改变候选顺序。

- **输入法运行状态**：按当前状态提供检查安装、启动、重新加载或直接启用入口；已加载时直接启用，不重启 Fcitx5。词语、剪贴板与学习记录使用紧凑列表，数量随状态刷新；外观与输入设置直接进入。学习记录页固定搜索与分页，表格内部滚动，选中后显示详情及操作。
- **输入与快捷键**：配置启用状态、默认输入状态、中英文切换快捷键、以词定字和中文标点；单独的 Shift 与组合键统一在同一个控件中直接按键录制，按 `Esc` 取消。输入方案支持全拼/简拼、小鹤双拼、自然码双拼，共用个人词典和完整拼音学习记录。模糊音支持 `z/zh`、`c/ch`、`s/sh`、`l/n`、`en/eng`、`in/ing` 六组独立开关，默认开启；在拼音方案内展开模糊音即可调整，搜索对应设置会自动展开定位。方案与模糊音保存后自动应用并保留正在输入的按键。输入状态内可开启按应用记忆，并管理应用默认中英规则；规则按 Fcitx 应用标识精确匹配，保存后下次激活应用生效。标点内可调整成对补全、智能半角保护，并在“更多标点设置”选择下划线样式、搜索和编辑逐键固定输出；逐键自定义优先，删除规则恢复原行为。快捷键区可关闭 `Ctrl+Shift+BackSpace` 撤销重选：支持应用内，15 秒内撤回最近一次普通候选提交，新输入、移动光标或切换应用后失效。撤销部分选词不把已撤销片段误学成新词；完整英文删掉时才有相应的删除反馈，编辑其中一部分不误罚。规则弹窗确认后仍需主窗口“保存设置”，取消或放弃修改不写配置。详见[输入编辑功能接口](docs/输入编辑功能接口.md)。
- **外观**：按可容纳 3–9 个单字候选设置栏宽，词组按实际长度自动分页，翻到已加载末页会按需续取原生候选，已显示项保持原位置；选择已安装字体及 14–28 px 字号，提供紧凑／标准／宽松间距，以及素笺、宣纸、青瓷、松烟四种候选配色；圆润／方正／胶囊轮廓可独立搭配，管理数字选词、英文释义、方向键和候选翻页。顶部预览复用输入法实际的布局与绘制，可切换单字、双字和混合词组示例，在同一栏宽下比较当前页容量。窗口较窄时，预览会自动缩小，不改变实际候选栏的字号；预览不记录学习，也不修改候选排序规则。常规外观设置会自动保存，实际候选栏和剪贴板菜单也会更新。Ubuntu 的 GNOME Wayland 桌面同样使用这套候选栏绘制。
- **词库与短语**：输入词条后从本地离线词库自动建议拼音；已有词优先使用整词读音，新词按汉字组合建议。人名、多音字可直接修改读音或从列表选择；没有可用读音时可手动填写完整拼音。排序加成默认使用 0，收在「高级设置」中，普通添加无需调整。编辑保留已有拼音和排序加成，词条列表以词条和拼音为主；继续支持搜索、删除、导入和导出，导入前可检查冲突与合并结果。保存后运行中的输入法会自动读取词典，通常约 2 秒生效。 同一模块内可切换至「快捷短语」，按缩写或固定文本搜索并新增、编辑、删除；点击「保存短语」（Ctrl+S）单独保存并应用，「放弃短语修改」保留已保存内容。外部修改冲突时可检查并确认合并，应用失败可单独重试。默认按 Super+; 触发快速输入，再输入缩写选词；需要启用 Fcitx5“快速输入 / Quick Phrase”插件，自定义快捷键以用户配置为准。接口与接线说明见 [快捷短语接口](docs/快捷短语接口.md)。
- **剪贴板**：历史内容优先展示，V+2 开关与触发键收在「剪贴板设置」中，搜索定位时自动展开。记录使用类型图标与配色区分文本、链接与代码；默认最多预览两行，超出内容按需展开，全文阅读区可独立滚动并选择文字。复制保留完整内容，删除和清空需要确认。
- **学习开关与记录**：控制候选选择记忆与上下文排序；开启时，获准的当前前文也参与本地语言模型的多字候选与整句解码，无需先反复学习同一句话。关闭上下文或学习、进入敏感输入时停用该语境能力。反复选定的新词还可参与整句解码，与未见过的前后缀组合；关闭学习或进入敏感输入时停用，清空学习后同步移除。页面显示读取进度、记录数量和空库状态；读取失败时显示原因并可重试。清空前自动备份并校验，失败时保留记录；操作结果和备份位置会留在页面上，不被后台统计刷新覆盖。
- **关于与更新**：点击「检查更新」在线查询官方最新正式版本，无需管理员授权；发现新版后主按钮变为「下载更新」，在客户端内下载匹配安装渠道的官方安装包并显示进度；校验完成后点击「重启并更新」，自动安装并重新打开客户端。「重新检查」保留在检查详情中；更新说明、升级引导按需展开。页面自动读取的本地缓存结果明确标注范围；安装渠道未知时不猜测升级命令。搜索详情中的控件时会自动展开对应条目。
- **维护**：先显示能否正常输入与下一步建议，区分正常运行、等待切换、无输入焦点与不可用；技术检测值收在「运行详情」中，支持手动刷新和重载。

「输入 → 输入辅助」提供临时英文（`Ctrl+Shift+E`）、拆字查字（`u+`）和离线计算器（`v=`）开关。全拼输入 `v` 时，候选菜单也提供「离线计算器 (V=)」，可点选或用 Tab 选中后按空格进入；`v123` 等数字宏保持原用法。拆字和计算器可在原生弹窗中试用，查看部件、结果或简短错误，不必在正文中反复尝试。「快捷键 → 候选置顶」可按方案和输入搜索、新增、更换或取消规则；新增从实际完整候选中选择，不生成新词，也不恢复被屏蔽的词。规则弹窗取消不改设置，确认后按普通设置自动保存。详细触发方式、限制与接口见 [输入辅助功能接口](docs/输入辅助功能接口.md)。

「输入 → 简繁输出」读取 Fcitx 的实际状态及自定义快捷键，切换立即生效；自绘候选栏和上屏文字同步转换。「输入辅助 → 符号搜索」可按分类、中文、拼音或英文浏览符号、复制及管理收藏，确认后按普通设置自动保存。「剪贴板」支持后台搜索、仅看收藏、收藏与取消，以及分别清空历史和收藏；这些操作即时保存，清空历史保留收藏。入口、数据边界及 Fcitx 插件要求见 [输入扩展功能接口](docs/输入扩展功能接口.md)。

客户端皮肤写在原设置文件的 `appearance.client_theme=system|pure|paper|jade|obsidian`。候选栏是否一起换色，由 `appearance.sync_candidate_theme` 控制。以前选的经典蓝会转为素笺，暖砂橙和玫瑰粉转为宣纸，深色系转为松烟；字体、轮廓和间距仍可单独设置。

左侧搜索框按名称与说明定位设置。按 `Ctrl+F` 聚焦搜索，`Tab` 或下方向键进入结果，`Esc` 收起。常规设置自动写入；遇到不能保存的值，可按提示定位或重试。改候选外观不需要重启 Fcitx5。

候选栏保留三档风格：**简约**用浅色衬底标出当前词，**标准**用实色，**质感**增加柔光。风格、配色、轮廓和间距可以自由搭配。风格通过 `candidate.style=minimal|standard|textured` 保存；新安装默认简约，已有配置未指定风格时保留旧版的标准。详见[候选框材质设计](docs/候选框材质设计.md)。

单独选择的候选配色通过 `candidate.theme=light|paper|jade|dark` 保存；轮廓通过 `candidate.shape=rounded|square|capsule` 保存。切换时能直接看到预览，设置会自动保存并应用到实际输入和剪贴板菜单。如果不喜欢，选回原来的颜色即可。

### 在线更新与缓存

进入「关于与更新」页面时只读取本地缓存。点击「检查更新」后，通过 HTTPS 查询 GitHub 官方仓库的最新正式发布，无需刷新系统软件源或输入管理员密码。发现新版后主按钮变为「下载更新」，下载匹配当前安装渠道的官方安装包并核对 SHA256；检查详情中仍可重新查询。下载完成后点击「重启并更新」，客户端沿用原安装前缀和渠道完成安装，随后重启输入法并重新打开设置。存在未保存的设置时，先选择保存、放弃或暂不更新。检查与下载在后台进行，不阻塞界面，也不请求管理员密码。

网络失败或发布信息无效时会显示原因，不把旧缓存当作本次成功检查的结果。安装渠道从正在运行的客户端目录识别，支持用户安装目录与自定义前缀。下载或安装失败时，简短原因直接显示在更新卡片中，完整诊断保留在「检查详情」；底部通知保持单行，5 秒后自动消失。安装失败会保留已下载的安装包，可重试安装。DEB 使用 APT 安装下载的本地包，RPM 使用 DNF 并保留签名校验，脚本安装调用发布包的一键安装程序及原有备份流程，不自动跨渠道覆盖。系统包安装时仍使用系统原有授权机制。当前预编译资产面向 Linux x86_64，DEB 对应 Ubuntu 24.04 / 26.04、RPM 对应 openEuler 24.03/24.09，便携包要求 glibc 2.34 及匹配运行库；没有兼容包时说明原因，不盲目安装。需要在终端升级时可执行：

```bash
# Ubuntu / Debian
sudo apt update
sudo apt install --only-upgrade modernime
# openEuler
sudo dnf makecache --refresh
sudo dnf upgrade modernime
```

「可用版本」保留软件源查询到的版本，即使它低于当前安装版本，也不会用当前版本替换。检查期间暂时禁用重复检查和复制命令；查询失败或输出截断时显示相应原因与重试建议。安装渠道无法识别时明确显示「未识别」。检查结果仅覆盖已配置的软件源，不表示未配置渠道的发行状态，也不证明本地数据健康。实际升级仍由系统包管理器执行。

源码和便携包安装属于 `script` 渠道。源码用户可在仓库执行 `git pull --ff-only && ./install.sh`；便携包用户下载新版后重新运行其安装脚本。若希望持续通过 APT / DNF 升级，先按上文配置签名软件源，再使用 `modernime-migrate-channel` 迁移渠道。升级完成后关闭并重新打开设置客户端以显示新版本；用户词典与学习数据按安装生命周期规则保留。

## 直接使用 CMake

不使用安装脚本时，可以使用已经包含 Fcitx5、LibIME、设置客户端和测试选项的预设：

```bash
cmake --preset fcitx5-debug
cmake --build --preset fcitx5-debug
ctest --preset fcitx5-debug
cmake --install build/fcitx5-debug
```

直接执行 `cmake --install` 只负责安装 CMake 目标，不会代替 `install.sh` 生成当前桌面快捷方式、用户环境文件和自动启动文件。需要完整的一键安装体验时，请使用 `./install.sh`。

扩展词典安装在：

```text
~/.local/share/modernime/pinyin/modernime-knowledge.dict
```

自定义 `MODERNIME_PREFIX` 时会跟随该前缀安装到
`share/modernime/pinyin/modernime-knowledge.dict`。这份词典在本地离线加载，正常构建和运行不需要 Python 或网络；Python 只用于维护者重新生成数据。

## Fcitx5 启动与检查

在正常桌面会话中，安装脚本会尝试自动重载。若输入法没有立即出现，可以在当前用户终端执行：

```bash
modernime-session-init
```

检查当前输入法和 Fcitx5 状态：

```bash
fcitx5-remote -n
fcitx5-remote
```

不要重复启动多个 Fcitx5 实例。如果终端提示已有 Fcitx5 正在运行，应使用 `fcitx5-remote -r` 重载现有实例。

`modernime-session-init` 会检查当前会话：Fcitx5 未运行时通过 `modernime-session-runner` 启动，有进程时重载配置；没有编辑器输入焦点时以输入法注册状态判断就绪。状态查询有超时，避免断连时一直等待。自定义 `MODERNIME_CONFIG_HOME` 同时用于写入配置和启动进程，含空格的前缀也可用于桌面自启。自启与初始化启动的受管进程异常退出（包括强杀）后，按 1、2、4 秒间隔最多重启三次，稳定运行一分钟后重置次数；正常退出、会话总线或原有 Xauthority 消失后停止恢复。不会替换其他入口已经启动的 Fcitx5，也不接管它；此类已有进程需要正常退出后重新运行初始化才能获得恢复能力。此机制不依赖 GNOME 或 systemd 的图形会话目标，适用于 UKUI/X11。

Ubuntu 24.04 和本次实测的 openEuler 24.03 所带 `fcitx5-remote` 支持 `--check`，初始化查询会使用它，避免 D-Bus 抢先启动一个未受监护的进程。更旧版本没有此选项时保留原有激活方式；要获得受管启动，应通过登录自启入口启动。

支持 `--check` 时，监护程序每半秒采样有焦点时的 Fcitx 输入法标识及激活状态，异常重启后恢复最近一次采样；快照仅存于内存，不记录输入文字，也不修改用户设置。崩溃瞬间尚未采样的切换和未上屏内容无法恢复。

GNOME 扩展仅在当前 GNOME 图形与 DBus 会话中自动部署。ModernIME 对自己创建的完整副本记录基线；已有副本、用户修改及旧版无所有权记录的副本均保留，不覆盖、不自动启用。仅在 GNOME Shell 返回的扩展路径与受管目录一致时申请启用，用户后续禁用不会被重复初始化撤销。首次复制后 Shell 可能尚未发现扩展，此时会提示待加载：重新登录后运行 `modernime-session-init`。若已手动确认需要启用，可运行 `gnome-extensions enable modernime-panel@sunshine134679.github.io`。更新扩展文件后也需重新登录才能确认加载新代码。

项目面板使用独立标识 `modernime-panel@sunshine134679.github.io`，避免被 extensions.gnome.org 的上游 Kimpanel 更新替换。升级先发布新版，确认 Shell 已发现后才移除未修改的受管旧副本；尚未发现时保留旧面板，重新登录后再次运行会话初始化。用户禁用偏好、第三方或修改过的旧副本均保留。若旧 Kimpanel 仍启用，初始化会提示先停用它，再启用 ModernIME Input Panel，避免两个面板争用同一协议；扩展中的字体等偏好保持。

文件部署、启用申请与 Shell 当前活动状态分别报告。schema 严格编译或启用失败时，会话初始化返回非零；若安装/渠道迁移的程序事务已经提交，会明确提示“文件已安装/包迁移已完成，初始化未完成”。修复提示中的问题后重跑 `modernime-session-init`，无需重复安装或迁移。自定义 prefix、config-home、data-home 时，重试需沿用对应的 `MODERNIME_PREFIX`、`MODERNIME_CONFIG_HOME`、`MODERNIME_DATA_HOME`。

### 稳定性与长期使用

- 用户词典重载会跳过 LibIME 不接受的拼音条目，避免单个错误词条终止输入进程；歧义拼音拆分按图节点计算，避免穷举大量路径导致卡顿。
- 学习快照按词条分片共享，只更新受影响的分片并预建索引；满容量新增词也只局部淘汰，避免周期性的整库合并卡顿。敏感输入及关闭学习期间不参与共享造词计数，恢复后不会补记。
- 存储启动失败或持续写入失败时，待写学习队列保留最近 100 条事件；后续输入或刷新会触发有界重试，存储恢复后可继续保存。已持久化词库容量仍为 200,000 条，临时故障队列上限不影响历史词库。
- 学习开启时删除候选，系统中文、个人学习和英文补全都遵守同一屏蔽记录，重启后仍有效；明确重新提交该词可恢复学习。关闭学习或处于敏感输入时不执行候选删除，已有屏蔽继续生效。英文补全按完整单词记忆，兼容旧版前缀学习记录。
- 主动筛选后确认的词同样参与学习，反复选择部分词会按实际消费范围提权。输入中清空学习会丢弃旧的造词片段，保留尚未输入完的拼音，新选择可正常重新学习。
- 学习部分词时，加分不再受整句内部拆词方式影响，避免只学习“怎么”却让“怎么会是”错误压过“怎么回事”；重叠的已学词不会重复加分。
- 词典外英文首次输入仅保留学习观察，累计两次后才用于自动补全，旧库的一次误输也遵守此规则；内置英文首次学习保持即时生效。中文模式下，具有词汇证据的元音首字母简拼和混拼保持中文优先，避免生僻英文人名挤占前排。
- 上屏后删字留下单字，会在下一次正常输入前确认并提权；继续删光或仅移动光标不会学习中间残字。有效的空文本会清除旧上下文，密码与敏感场景不会保留待学习内容。
- LMDB 批量学习、上下文裁剪和清空代次使用事务保护：失败整批回滚，重试不重复计数；每词最多八个非空上下文变体，重启后保持一致。
- 设置保存使用后台状态查询，避免远程进程迟缓时阻塞设置窗口；旧重载结果不会覆盖较新的保存状态。
- 词条编辑和删除按打开对话框时的词典版本保存；期间外部修改或刷新会提示冲突，不覆盖其他词条。编辑草稿会保留，原词条已被删除时可点“添加”继续编辑。
- 源码升级只备份将覆盖的安装文件，失败时恢复程序文件并保留升级期间新增的学习和配置。SQLite/LMDB 在线备份校验各自的一致性快照，不会因正常并发输入导致行数误报。
- 数据备份与恢复支持标准 `XDG_DATA_HOME`、`XDG_CONFIG_HOME`，无需额外设置 ModernIME 专用路径。渠道迁移按原所有权记录更新会话启动、环境和桌面入口，保留用户自行修改的文件。
- 便携包安装器内置发行版本，不需要源码或 CMake 缓存；在临时目录运行安装器时，必须明确指定安装前缀，保护检查会在用户数据备份之前执行。`--allow-missing-deps` 等开关不会代替前缀授权。

开发验证运行 `ctest --test-dir build/fcitx5-debug --output-on-failure` 和 `./tests/verify_fresh_clone.sh`。后者在临时 Git 快照中纳入暂存、未暂存和未跟踪改动，再全新克隆、离线安装与卸载；不会修改原工作区的 Git 索引或提交。验证入口隔离 HOME、XDG、ModernIME 数据/配置/构建目录及显示与 D-Bus 会话，取消继承的跳测、GTest 过滤与 Git 路径覆盖，禁止重启日常输入法。CTest 串行执行以保留原生性能门禁，构建并行度仍可通过 `CMAKE_BUILD_PARALLEL_LEVEL` 设置。

若本轮功能回归已完成，仅需验证新克隆的安装交付，可运行 `./tests/verify_fresh_clone.sh --install-only --keep`。该模式仍从干净源码构建并实际安装、检查已安装客户端与插件发现、核对 GNOME 面板标识、执行卸载，但明确跳过通用 CTest/GTest/Benchmark；它不等于完整回归通过，需与本轮已有功能证据配合使用。默认模式的必需测试和报告核验保持不变。

需要保留失败现场或验收证据时运行 `./tests/verify_fresh_clone.sh --keep`，脚本会打印本次目录的绝对路径；默认成功或失败后均清理。保留目录包含源快照 SHA、克隆、构建和安装清单，子测试自行清理的临时对象不保留。源码安装的同一次 CTest 会在构建目录 `Testing/` 中生成 `install-registered.json`、`install-junit.xml` 和 `install-gtest.xml`；fresh-clone 默认模式要求这些原生报告齐全，并按 full/final/headless 核对必需项。安装或测试失败、缺报告、缺必需项、非法跳过或卸载失败均返回非零。无图形环境允许的桌面测试跳过单独记录，不能代替 GNOME/X11、Wayland 或缩放场景的实机验收。

这是环境隔离验证，并非虚拟机或发行版依赖容器：它仍使用本机工具链、系统库及 CMake 实际找到的只读依赖。显式 CMake 依赖搜索路径可以保留，验收时应记录 `CMakeCache.txt` 中的实际来源；命中用户目录中的开发库不能称为干净系统依赖验证。

候选排序采用有界基础先验与常用单字显著度先验，冷启动下常用单字（如“试”、“键”）进入前 5 且核心字稳居第 1；长句输入（如 `nihaoshijie`）中未学习单字前缀（如“你”）直接进入首页候选并支持单字消费。强历史竞争下成熟学习者享受休眠折扣折减，连续选择目标（如 50 次）后彻底扭转偏好，并在进程重开后稳定保持首选。英文前缀补全（如 `compu`）保留最多 3 项合法未屏蔽预测并消费实际输入字节，同时严格保持短拼中文保护与中英双属性仲裁规则。近期明确选择窗口只属于当前会话，失焦/显式重置、敏感或禁学会清理，不作为永久置顶。已有真实学习次数和原时间衰减保留。关闭学习仍遵守已有删除屏蔽，禁学时不会创建新学习数据库。

解码评分按 LibIME 的高分更优语义参与候选排序，纠错与近音补充保留适度扣分；个人词没有原生解码分时，由自身学习和词典证据排序。此次修复保留既有学习、消费范围及权重，固定 78 组输入的首选保持一致；这不代表已经证明整体准确率提升。验证与回退范围见[候选解码评分验收](https://github.com/WgSoLg/ModernIME/blob/a44f9ac71241130e50c207340fd53133d4372b67/docs/%E5%80%99%E9%80%89%E8%A7%A3%E7%A0%81%E8%AF%84%E5%88%86%E9%AA%8C%E6%94%B6-2026-11-08.md)。

算法维护从[架构与特性契约](docs/ALGORITHM_ARCHITECTURE.md)进入：查模块职责、数据流、参数用途和成熟特性的保护边界；新增、调整或删除特性按[算法变更指南](docs/ALGORITHM_CHANGE_GUIDE.md)记录影响与验证。已实现特性及体验底线继续保存在[算法演化手册](docs/ALGORITHM_EVOLUTION.md)。架构中的迁移阶段和拟建 CI 检查是后续设计，不代表已经完成代码重构。

候选栏的[排序、混排与排版架构](docs/CANDIDATE_PIPELINE_ARCHITECTURE.md)进一步区分评分、整句/前缀组合、宽度分页与选择映射，包含“词频增长但最终位置不变”的隔离回放证据、模块职责及端到端晋升验收目标。核心代码已拆分为召回采集、统一特征、有界先验/排序、会话近期意图、前缀证据和中文席位编排模块；英文/宏统一仲裁、完整追踪与契约 CI 仍按文档渐进迁移。

[个性化与候选栏模拟使用记录](docs/ALGORITHM_USAGE_SIMULATION_2026-10-15.md)记录当前真实引擎逐键回放、连续选词、持久化重载及多尺寸分页选词的结果，并提供可重复运行的人工诊断入口；保留修复前证据，并在第 8 节记录结构优化后的对照结果和测试入口。

## 常用功能与核心特性

- **剪贴板搜索与收藏**：`V+2` 面板按 `Ctrl+F` 搜索，`Ctrl+D` 收藏/取消当前条目；收藏独立保存，清空历史会保留收藏。客户端中文搜索和存储接口见 [输入扩展功能接口](docs/输入扩展功能接口.md)。
- **离线符号搜索**：输入 `v;` 后按中文符号的拼音或英文别名查找，支持标点、数学、单位、箭头、表情及收藏。目录与客户端分类/收藏接口见 [输入扩展功能接口](docs/输入扩展功能接口.md)。
- **简繁切换**：复用 Fcitx `chttrans` 模块的原生动作与快捷键（默认 `Ctrl+Shift+F`），保留现有转换配置；客户端接口见 [输入扩展功能接口](docs/输入扩展功能接口.md)。
- **输入辅助**：支持 `Ctrl+Shift+E` 临时英文、按方案/输入保存的候选置顶、`u+` 后输入部件拼音的离线拆字查字（如 `mumu → 林`），以及 `v=` 离线计算器（如 `v=(2+3)*4 → 20`）。设置及客户端查询接入见 [输入辅助功能接口](docs/输入辅助功能接口.md)。
- **离线词库包、候选筛选与后端管理接口**：支持学习记录搜索/分页/单项忘记与解除屏蔽、离线专业词库包与中英混合词管理、用户数据导出/预览/选择恢复（剪贴板默认不进入备份）、输入拼音后按反引号 `` ` `` 进行候选笔画/部件筛选，以及按应用兼容诊断；管理服务通过会话 DBus `org.modernime.Backend1.Execute` 调用，接口与边界见 [后端扩展接口](docs/后端扩展接口.md)。
- **启动预热**：预热 X11 窗口、字体缓存与学习数据，减少首次输入的准备工作；实际响应时间取决于桌面、模型、机器和存储，不能据此视为零延迟。
- **候选缩放适配**：X11 自绘候选栏将光标的物理像素坐标转换为 GTK 逻辑坐标，支持 100%/200% 定位；输入过程中改变 GTK 缩放会重新度量和分页，旧绘制区域不能继续选词。Wayland 继续使用桌面原生面板。
- **托盘与面板快捷入口**：X11 托盘提供中英文切换，以及设置、个人词典、剪贴板历史、系统与诊断入口；GNOME 原生输入法菜单中提供同一组“ModernIME 设置”子菜单。点击直接打开客户端对应页面，已有窗口复用；中英文切换沿用输入法自身的状态动作。自定义前缀安装优先启动插件同目录树中的客户端。
- **正反斜线双键顿号兼容**：全面兼容不同操作系统的打字肌肉记忆，在中文输入状态下按下正斜线 `/` 或反斜线 `\` 均直接上屏中文顿号 `、`；同时在数字（如 `1/2`、`2026/09`）与英文路径中智能维持半角直通；
- **全量中文标点与智能半角直通**：
  - 支持 `（）`、`【】`、`《》`、`“”`、`‘’` 成对补全、光标居中、闭符号跳过和空对删除；需要应用支持周边文本，无选区时生效。
  - 新增连续 ASCII 标识符标点保护、下划线偏好、逐键映射和按应用默认/记忆中英模式。普通候选上屏后可在 15 秒内按 `Ctrl+Shift+BackSpace` 撤销并恢复拼音，支持部分选词。设置界面接入说明、默认值和兼容边界见 [输入编辑功能接口](docs/输入编辑功能接口.md)。
  - 默认智能模式下，尚未选词时按 `_` 保留原始拼写，如 `foo_bar`、`inter_name`；先确认中文候选再按 `_` 或独立输入时仍输出破折号 `——`。
  - 中文状态下支持完整全角标点映射：书名号 `<` -> `《`、`>` -> `》`；方头括号 `[` -> `【`、`]` -> `】`；人民币符号 `$` -> `￥`；省略号 `^` -> `……`；破折号 `_` -> `——`；波浪号 `~` -> `～`；以及常见标点 `.` -> `。`、`,` -> `，`、`?` -> `？`、`!` -> `！`、`:` -> `：`、`;` -> `；`；
  - **智能数字/英文上下文识别**：输入 IP 地址、浮点数或时间（如 `3.14`、`10:30`、`192.168.1.1`）时保留半角分隔符。全拼下启用智能标点和临时英文后，明确的网址和邮箱可整段编辑；明确的大写英文标识符可续输入数字（如 `USB3.0`、`IPv6`、`STM32F103`），普通中文数字选词和自定义标点不变；
- **中英文快捷键极速切换与游戏化按键录制**：
  - **单键 Shift 极速切换**：按下并释放单侧 `Shift` 键即可瞬间在中英文模式之间极速切换；带修饰键（如 `Shift + A` 输入大写字母）智能识别不误触；
  - **游戏同款直接按键录制（Key Grabber）**：在设置客户端的「快捷键」页面中，中英文切换快捷键全面升级为游戏改键交互。可直接点击「Shift」设为单键切换，也可点击当前快捷键按钮后在物理键盘上敲下目标按键或组合键（如 `Control_L+space`、`Control_R+space`、`Alt_L+space`、`Shift_L` 等）即可瞬间捕获并持久化保存；支持按 `Esc` 随时撤销录制或一键「恢复默认」，彻底终结手动输入键名字符串的繁琐易错体验；
- **动态系统日期与时间宏、大写数字与微信同款符号系统**：
  - 输入总开关即时作用于已有输入上下文；关闭后 Shift 与 Toggle 快捷键无法重新启用，重新开启保留此前临时中英模式。
  - 普通拼音组合后输入 `0`（含小键盘）会先提交原始拼音，再将数字交给应用，保持输入顺序。
  - **`v` 模式大写数字与金额换算**：输入 `v` 引导数字（如 `v12345`），首选即出大写金额 `壹万贰仟叁佰肆拾伍元整`，次选标准大写 `一万二千三百四十五`，三选纯数字 `12345`；关闭数字选词后仍可输入数字宏、金额小数和剪贴板触发数字；支持小数（如 `v88.5` -> `捌拾捌元伍角整`），财务会计录入效率翻倍；
  - **动态系统日期时间**：输入 `rq` 提供当前日期（如 `2026年9月23日`、`2026-09-23`），输入 `sj` 提供当前时间（如 `20:30`），输入 `xq` 提供当前星期（如 `星期三`、`周三`）；
  - **标点符号与特殊字符名称次选直出**：输入标点名称（如 `gantanhao` / `gan'tan'hao`），首选为中文词汇 `感叹号`，次选（第 2 候选）即为符号 `！`，三选为半角 `!`；支持 `wenhao` -> `？`、`douhao` -> `，`、`juhao` -> `。`、`dunhao` -> `、`、`fenhao` -> `；`、`maohao` -> `：`、`shuminghao` -> `《》`、`kuohao` -> `（）`、`shenglvehao` -> `……`、`pozhehao` -> `——`、`yinhao` -> `“”`、`bolangxian` -> `～`、`jiahao` -> `+`、`jianhao` -> `-` 等全部标点符号；
  - **希腊字母与学术符号**：拼音输入 `pi` -> `π`、`alpha` -> `α`、`beta` -> `β`、`gamma` -> `γ`、`delta` -> `δ`、`lambda` -> `λ`、`sigma` -> `σ`、`omega` -> `ω`、`phi` -> `φ` 等；
  - **数学公式与度量单位**：输入 `pingfang` -> `²`、`lifang` -> `³`、`sheshidu` -> `℃`、`zhengfu` -> `±`、`wuxian` -> `∞`、`yuedeng` -> `≈`、`budeng` -> `≠`、`suoyi` -> `∴`、`yuanyin` -> `∵`；
  - **货币与统计符号**：输入 `rmb` -> `¥`、`dollar` -> `$`、`ouyuan` -> `€`、`bang` -> `£`、`baifenbi` -> `%`、`qianfenbi` -> `‰`；
  - **图形、箭头与法律序号**：输入 `dui` -> `√`/`✔`、`cuo` -> `×`/`✖`、`jiantou` -> `→`/`←`/`↑`/`↓`、`sanjiao` -> `▲`/`△`、`wujiaoxing` -> `★`/`☆`、`jiefu` -> `§`、`duanluo` -> `¶`、`xuhao` -> `①`~`⑩`；
  - **热门社交 Emoji 表情直出**：输入 `haha` -> `😄`/`😂`、`xixi` -> `😆`、`zan` -> `👍`、`xin` -> `❤️`、`ku` -> `😭`、`ok` -> `👌`、`daniu`/`niubi` -> `🐂`、`doge` -> `🐶` 等；
- **内核稳定性防线（Crash Guard & LibIME 安全保护）**：
  - 自动检测并安全剥离拼音末尾孤立单引号 `'`，彻底消除 LibIME 在分词断句时的 `std::out_of_range` 越界与空音节异常崩溃；
  - 核心按键分发采用全局异常隔离与防御性状态回退，在高吞吐极速连续击键下坚如磐石、零闪退；
- **中文输入与候选交互**：输入拼音后使用数字键选择候选，支持上下方向键（Up/Down）快速翻行，支持 Tab/Shift+Tab 逐项移动高亮，支持鼠标左键选择候选；列表、页面或输入窗口变化时拒绝失效点击，绘制期间已在本地排队的点击不会按新页面解释；
- **候选外观自定义与即时热重载**：候选栏支持按单字候选容量（3~9 个）自定义栏宽与字号（14~28 px），保持固定宽度并按候选文字长度自适应排版，设置修改后后台文件监听即刻热生效；
- **动态分页**：候选栏按当前候选文字长度与字号动态决定单页显示数量；X11 自绘候选栏还会按光标所在显示器工作区限制宽度，窄屏自动增加分页，光标移动时跟随定位。翻页、方向键和数字键共享连续索引，不会跳过候选；
- **多粒度候选**：输入较长拼音时，首屏会同时提供可信的整句、常用短语和短词候选，减少仅末字不同的整句同音结果占满候选列表；
- **部分选词**：包括模糊音候选在内，选择短语候选时只提交该短语，尚未消耗的原始拼音会继续保留并转换。例如输入 `nihaoalaodi` 后选择“你好啊”，会保留 `laodi` 继续选词；
- **个人词混拼与 AI 术语**：正常分段学会的个人词可通过全拼、纯简拼和逐音节混拼召回，例如 `zi'dai'li`、`zdl`、`zdaili`、`zidli`；显式隔音符也参与音节对齐。离线词典补充“子代理”“主代理”“多智能体”“工具调用”等术语。冷库简拼候选仍受既有排序影响，存在候选不代表所有写法都能首选。
- **口语长句组合**：校准“那你、你继续、说吧”等常用片段，改善“那你继续说吧”等整句拼写；可空格提交整句或逐段选词续打。两项 AI 术语的词典权重经常用简拼对照校准，`zdl` 仍保留“战斗力”首选。
- **智能简拼与高频校准**：全面支持单声母及复合声母（`zh`/`ch`/`sh`）简拼；内置高频简拼校准（如 `bj` 优先“北京”、`dl` 优先“登录”、`sh` 优先“上海”、`wsm` 优先“为什么”、`yqhc` 优先“一气呵成”）；输入复合声母（如 `yqch`）时智能召回拼音候选，防止过早被英文字符抢占，同时保留 `who` 等自然英文词的原生优先上屏；
- **完整词组与纠错学习**：有界补齐词典已收录的部分简拼词组和含元音的混拼组合，反复确认过的整词也能在明确轻微错序时继续召回。强前文支持正确读音时优先正确拼音，保留其他纠错候选；未学过的口语长句仍受词典、句子解码和语言模型限制。
- **国家通用规范汉字分级防护与怪词/生僻词专项治理**：
  - **《通用规范汉字表》分级防护与 O(1) 罕见字过滤**：内置高频常用汉字与 GB2312 一级常用字（3,755 字）分级防护位图，赋予优先成词权重；针对二级字、生僻冷僻字及康熙部首单字（如 `丨`、`丶`、`艹`、`屮`、`彡` 等）实施大幅降权惩罚（+100.0），彻底根除首屏候选栏被怪词、古汉语冷字或单部首符号挤占篡位的问题；
  - **单音节英文次选消除机制**：彻底消除 137 个单音节拼音（如 `de`、`ge`、`da`、`an`、`ba`、`bi`、`bo`、`ca` 等）第 2 候选常年被无意义生硬英文单词（如 `de`, `ge`, `da`）霸占的问题，单音节输入下原始英文自动沉底至尾部候选，确保前排全部为地道中文（如 `de` -> `的/得/地`、`ge` -> `各/个/歌`、`da` -> `大/打/达`）；同时白名单精准豁免兼具中英双属性的高频英文（如 `can` 保留次选；`like` 为双音节自然呈现）；
  - **单音节严格禁用模糊音插队**：模糊音（平翘舌、前后鼻音）仅在多音节输入或长句纠错中智能激活；在单音节（如 `cang`, `cao`, `cai`）输入时严格锁定精确声韵母，杜绝输入 `cang` 冒出 `常`、输入 `cao` 冒出 `超`、输入 `cai` 冒出 `柴` 的怪异跨拼音插队；
  - **真实词汇成词度（Lexicality）优选与散字组合抑制**：针对系统词典高频成词与扩展词库赋予成词奖励（-3.0），抑制语言模型基于单字暴力笛卡尔积拼凑出的无意义伪词组合；对词频偏低或两字专名（如生僻地名、古籍人名）建立基准抑制，确保“开发”、“怎么”、“当时”等日常生活词汇稳居首选；
  - **高频口语变音与城市/问候简拼直出**：针对高频口语别音误读 `weishime` 自动归一化映射为 `weishenme` 并直出 `为什么`；内置高频问候简拼 `nh` 直出 `你好`、零声母城市简拼 `xa` 智能映射 `xi'an` 直出 `西安`（并智能抑制生僻英文补全 `xanadu`），打字行云流水；
- **极速击键五阶全维度智能拼音容错引擎（Typo Correction）与高频口语长句防劫持**：
  - **双手交替换位与翘舌错位极速纠偏**：极速盲打时右手与左手落键先后的典型错序瞬间复原（如 `snaqian` -> “三千” #1、`sna` -> “三” #1、`cna` -> “残/参” #1、`zna` -> “赞” #1、`zhnag` -> “张” #1、`shnag` -> “商” #1 等）；
  - **介母主元音与鼻韵母反转智能还原**：解决打太快手指交错产生的介音反转（如 `jai` -> “家” #1、`jaiting` -> “家庭” #1、`xai` -> “下” #1、`qai` -> “恰” #1、`jain` -> “见” #1、`tain` -> “天” #1、`gaun` -> “关” #1、`haun` -> “换” #1 等），精准对齐国家通用一级规范常用字；
  - **生僻拼凑词截断根治与日常高频口语长句守护**：全面扩建日常高频口语与打字常见四字长句词库，输入 `dataikuaile` 稳居首选 “打太快了” #1（彻底根除被生硬生僻双字词如 “打胎快乐” 截断截胡的荒谬现象）；同步守护 “开太快了”、“走太快了”、“想太多了”、“吃太饱了”、“来不及了”、“搞不懂了” 等海量常用表达；
  - **未匹配英文字母首位污染清零**：严禁非英文单词的 typo 拼音无脑置顶于第 1 候选（如彻底消灭 `1.snaqian`、`1.jai` 乱码），候选首位永远呈现地道中文候选；
  - **残缺韵尾漏击补全**：自动补偿后鼻音与三元音漏击（如 `zhogguo` -> “中国” #1、`beijig` -> “北京” #1、`xuesheg` -> “学生” #1、`pengyo` -> “朋友” #1）；
  - **重键连击抗抖去重**：自动清洗重复元音击键（如 `zhoongguo` -> “中国” #1、`sheeng` -> “生” #1），同时白名单保护合法双元音英文（如 `good`、`book`、`food`、`need`、`tool`、`keep`、`free` 等）；
  - **常见误键和连续输入纠错**：多按一个相邻键、连击，或在音节交界少按了相同字母时，可在有界条件下补回符合读音的候选；一处错序后继续输入长句，或出现两处明确不同误键时也可尝试纠错。正确全拼、合法简拼、英文及手动隔音符优先保留。
  - **QWERTY 物理相邻键误触校正**：基于物理键盘拓扑置换误触（如 `yop` -> “有” #1、`xiab` -> “先” #1、`jintiantianqibucup` -> “今天天气不错” #1）；
  - **英文前缀免疫保护**：严格区分真实长英文前缀与拼音换位，输入 `garag` 优先预测 `garage` #1，确保中英混输零误判；
  - **高频易错音内联读音提示（卡qiǎ住）**：把多音字词记混读音时自动教学——输入 `kazhu`（`卡` 记成 kǎ），首选以「卡qiǎ住」形式在字后内联标注规范读音 qiǎ（《现代汉语词典》第七版），同类覆盖 角色(jué)、睡觉(jiào)、银行(háng)、说服(shuō)、血液(xuè)、粗犷(guǎng) 等 32 个高频词（词表离线随仓库发布并经 Unicode Unihan 逐字校验）；打对读音（`qiazhu`）、简拼（`kzhu`）与错位拼一律不打扰；提示只改展示，不影响候选排序、身份与学习。
- **英文输入、中英双重属性仲裁与智能前缀补全**：内置逾 7.3 万常用离线英文核心词库及 Linux 开发者高频命令（如 `date`, `make`, `sudo`, `diff` 等）：
  - **纯英文单词首位直接上屏**：输入如 `fact`、`good`、`apple`、`test` 等单词时智能置顶为首位候选，按空格一键上屏；
  - **英文单词中文释义内联注释展示（设置页按需开启）**：当英文候选（包括纯英文置顶如 `apple`、前缀补全如 `gara` $\to$ `garage`）展示时，简明中文释义以候选词尾内联注释形式展示（如 `apple [苹果；家伙]`），**不再额外占用独立候选编号**，避免候选序号错位或抢占后续中文候选位；基于 2.56 MB 紧凑二进制词典（ECDICT 离线编译）与 `mmap` 二分查找，纯离线零开销；
  - **中英双重属性成词度仲裁与常用高频词汇防篡位**：当输入的内容既是英文又是合法拼音时（如 `name` -> `na'me`，`like` -> `li'ke`，`date` -> `da'te`），输入法基于词典成词度（Lexicality）进行统一仲裁——若拼音中文为系统词典正规高频成词（如 `name` -> “那么”，`like` -> “立刻”，`women` -> “我们”，`shanghai` -> “上海”），坚守中文词语优先原则，中文稳居首位候选（按空格直接上屏中文），英文词作为次位候选，严禁预测英文或偶发误选篡位挤占高频中文；若拼音中文仅为无词典依据的生僻散字拼凑（如 `date` -> “打特”，`case` -> “擦色”），英文单词默认直接置顶于首位候选，按空格直接上屏命令，且 Preedit 净化为纯净英文；
  - **前缀补全预测与自定义英文术语学习**：输入英文前缀（如 `gara` 自动预测 `garage` 置顶，`appl` 自动预测 `apple`，`syst` 自动预测 `system`，`windo` 自动预测 `window`），并支持自定义专业英文术语学习与前缀召回（如学习 `gnueabihf` 后输入 `gnu`/`gnue` 即可前缀补全）；
- **剪贴板历史与现代化便签卡片流**：
  - **输入时即时召唤**：在中文输入状态输入触发字母（默认 `v`）后紧跟触发数字（默认 `2`）即可打开剪贴板垂直列表；键盘上下方向键可在列表间逐项移动游标，普通横向候选栏支持按上下方向键整页快速翻页；全面支持鼠标左键无死区几何命中并直接单击选词上屏；
  - 外部删除或清空后，未变化的系统剪贴板不会重新收录；实际复制内容发生变化后才再次记录。没有待保存内容时不回写旧历史；保存失败的重试会在最新磁盘历史上合并新复制条目，保留外部删除结果。
  - 无读取权限或临时读取失败时保留历史文件，权限恢复后重读；只有确认结构损坏才在写入锁内重新核实并备份隔离，避免误处理外部编辑器已修复的历史。
  - 历史加载、重载与保存由后台线程处理。首次加载时 V+2 显示“正在读取剪贴板”，读取失败显示“剪贴板暂不可用”；提示不能上屏，加载完成后可直接选择，Esc 取消后不会自动重开。已打开的正常列表保持顺序，重新打开时使用最新历史。最多保留 30 条，每条不超过 1MiB；满容量长文本菜单仍有可感知的打开开销，实测范围见[异步持久化验收](https://github.com/WgSoLg/ModernIME/blob/a44f9ac71241130e50c207340fd53133d4372b67/docs/%E5%89%AA%E8%B4%B4%E6%9D%BF%E5%BC%82%E6%AD%A5%E6%8C%81%E4%B9%85%E5%8C%96%E9%AA%8C%E6%94%B6-2026-11-08.md)。
  - 仅在功能和输入总开关开启、ModernIME 为当前输入法、输入框有焦点且未标为 Password/Sensitive 时采集。启动或恢复采集后的首次读取仅建立基线，避免补记暂停期间的内容；首次轮询前的新复制也可能被跳过，之后内容发生变化才记录。此保护依赖应用正确报告敏感状态，不能识别所有复制来源；原有 Shift 中英切换不暂停采集。
  - **设置端历史管理**：设置客户端剪贴板页面采用紧凑记录卡片，以文字标签区分代码、网址、多行与纯文本，并显示行数；超过 2 行或 120 字符的长条目自动折叠精简预览，配备专属「展开 / 收起」按键实现无缝代码等宽展开；提供单项即时复制/删除与全量清空二次确认；删除按界面所选文本定位，即使外部插入或重排历史也不会删错条目；支持 `modernime-settings -c` 命令行直达；
- **智能个性化学习引擎（PersonalEngine）与 LMDB 高性能持久化**：
  - **科学调频与指数半衰期衰减**：融合对数词频平滑 $\alpha \ln(\text{count}+1)$、严格半衰期指数衰减 $\tau = T_{1/2}/\ln 2$ 与 Surrounding Text 上下文亲和加权；支持分段造词（如连续输入 `王→绍→龙` 自动聚合学习人名 `王绍龙`、`候选→栏` 聚合为 `候选栏`）、以词定字（`[` 提取首字、`]` 提取末字并按对应音节对齐学习）以及上屏后删字修正检测；
  - **单字与高频词基准保护防篡位机制**：针对单字、短拼（如 `de` $\to$ `的`）和系统核心高频词汇（如“那么”、“我们”、“上海”）建立基准保护防线，杜绝偶发性单次误选或长英文词将固有高频首选项篡位挤占的问题；
  - **Surrounding Text 上下文感知与隐私防线**：安全提取光标前 UTF-8 边界对齐上下文用于重排加权；在焦点切换、光标移动或重置时自动失效回退；在 `Password` 与 `Sensitive` 敏感输入场景下严格阻断上下文读取与学习落盘；
  - **LMDB 持久化与 SQLite 自动无损迁移**：支持基于 `MDB_DUPSORT` 精确游标与 `MDB_SET_RANGE` 范围游标的 LMDB 存储引擎（50,000 词条热路径 P99 仅 `20~39 us`），支持进程内同路径共享句柄、`MDB_MAP_FULL` 动态扩容、损坏备份自愈，以及从旧版 `learning.sqlite3` 到 LMDB 的自动无损迁移（保留原 SQLite 文件不删除）；
- **多行业专业深度词库与网络流行语全覆盖**：
  - **人名、日常高频表达与专业术语扩充**：内置多音字校验管线，覆盖常见人名、日常口语短语及六大行业术语，严格校验拼音与词频，杜绝新增词条抢占常用词；
  - **IT 与研发领域**：覆盖微服务、异步调用、中间件、负载均衡、依赖注入、容器化、持续集成、单点登录、灰度发布、单元测试等核心高频研发词汇；
  - **财务与会计领域**：覆盖应收账款、增值税专用发票、累计折旧、资产负债表、现金流量表、损益表、财务报表、结转成本、贷记卡、汇算清缴等；
  - **临床与医疗领域**：覆盖血常规、计算机断层扫描、磁共振成像、心电图、冠状动脉、扁桃体炎、动脉粥样硬化、支气管哮喘、葡萄糖注射液等；
  - **法律与法务领域**：覆盖民法典、知识产权、仲裁协议、连带保证、不动产权属、诉讼时效、侵权责任、违约责任、补充协议、不可抗力等；
  - **学术与科研领域**：覆盖交叉验证、置信区间、假设检验、梯度下降、神经网络、强化学习、随机变量、特征值、回归分析、协方差等；
  - **社交与网络流行**：覆盖吃瓜、躺平、绝绝子、破防、芭比Q、种草、拔草、摸鱼、凡尔赛、打工人等高频网民用语；
  - 专业词条权重与多音节词汇优化，确保行业专业术语优先级高于零碎拼凑单字；
- **用户词典与学习记录热重载**：设置客户端可管理本地词条和专业词汇，底层词典与学习缓存支持后台热重载；
- **学习数据清空**：设置端清空会自动刷新活动学习缓存，支持 SQLite WAL 与 LMDB；清空前尚未落盘的旧队列不会恢复已删记录，清空后的首次新选择可正常保存。轮询使用不等待写锁的只读连接，避免存储故障阻塞输入。
- **简拼学习排序**：高频简拼使用统一排序优先级，常用词保留默认保护；充分学习且评分优于可信常用词的候选可晋升首选，排序不依赖候选初始顺序。
- **默认离线安全**：候选转换、动态分页、模糊音与拼写恢复、简拼匹配、用户学习和扩展知识库均在本地运行，默认不发起任何网络请求。

## 快捷输入指南

以下列出金额、日期、符号和日常拼音的使用示例。实际候选会随模型、配置、上下文和个人学习变化。

### 1. `v` 模式大写金额与数字换算速查

针对财务会计、商务合同场景，全面支持 `v` 引导的大写金额与大写数字直出，无需切换外部转换工具：

| 键盘输入 | 首选（按空格直接上屏） | 次选 | 三选 | 典型应用场景 |
| :--- | :--- | :--- | :--- | :--- |
| `v12345` | `壹万贰仟叁佰肆拾伍元整` | `一万二千三百四十五` | `12345` | 银行转账、商务合同、报销发票 |
| `v88.5` | `捌拾捌元伍角整` | `八十八点五` | `88.5` | 零售收据、日常记账、餐费核算 |
| `v1000000000000` | `壹兆元整` | `一兆` | `1000000000000` | 兆级整数，零分组不追加单位 |
| `v1000000` | `壹佰万元整` | `一百万` | `1000000` | 大额资产结算、财务审计 |
| `v2026` | `贰仟零贰拾陆元整` | `二千零二十六` | `2026` | 年份大写、公文编号 |

整数转换支持去除前导零后最多16位（0–9999999999999999）；金额大写最多两位小数，不自动舍入。小数超过两位时仅提供保留全部小数位的中文数字及数字原文；整数超范围时保留数字原文。例如 `v1.001` 首选“一点零零一”，`v10000000000000000` 首选原数字。`v` 模式的数字键继续录入数字，使用空格或方向键选择后空格提交；回车提交含 `v` 的原始预编辑文本。

金额、数字、日期、时间及符号快捷转换正常上屏，但不计入个人词频或自动造词；删后反馈、删除候选与留字也不会将这些生成内容写入学习库。

### 2. 四阶智能拼音容错与击键抗抖速查

日常极速打字容易发生漏击、误碰邻键或按键颠倒，ModernIME 四阶智能纠错引擎可自动识别并在候选第一位精准纠正：

| 错误类别 | 错误输入用例 | 纠错后首选 #1 | 纠错机制与说明 |
| :--- | :--- | :--- | :--- |
| **残缺韵尾漏击** | `zhogguo` | **中国** | 自动补偿后鼻音缺失（`*og` -> `ong`） |
| **残缺韵尾漏击** | `beijig` | **北京** | 自动补偿后鼻音缺失（`*ig` -> `ing`） |
| **残缺韵尾漏击** | `xuesheg` | **学生** | 自动补偿后鼻音缺失（`*eg` -> `eng`） |
| **残缺韵尾漏击** | `pengyo` | **朋友** | 自动补偿三元音缺失（`*yo` -> `you`） |
| **重键连击抗抖** | `zhoongguo` | **中国** | 自动过滤意外连击元音，保护 `good`/`book` 等合法英文 |
| **物理邻键误触** | `yop` | **有** | 基于 QWERTY 键盘物理拓扑计算最近邻置换（`p` -> `u`） |
| **物理邻键误触** | `xiab` | **先** | 邻键校正（`b` -> `n`），优先成词 |
| **物理邻键误触** | `jintiantianqibucup` | **今天天气不错** | 长句复合容错（末尾 `p` 自动校正为 `o`） |
| **字母倒序颠倒** | `yuedign` | **约定** | 击键时序反转校正（`gn` -> `ng`） |
| **字母倒序颠倒** | `tina` | **天** | 经典错位还原（`ina` -> `ian`） |
| **字母倒序颠倒** | `chifna` | **吃饭** | 经典错位还原（`fna` -> `fan`） |

### 3. 希腊字母、数学度量、符号与 Emoji 表情速查

| 类别 | 拼音代码 | 候选输出 | 典型用途 |
| :--- | :--- | :--- | :--- |
| **标点符号** | `gantanhao`, `wenhao`, `douhao`, `juhao`, `dunhao`, `shuminghao`, `kuohao` | ！, ？, ，, 。, 、, 《》, （） | 输入标点名称次选直出对应标点符号 |
| **希腊字母** | `pi`, `alpha`, `beta`, `delta`, `lambda`, `sigma`, `omega` | π, α, β, δ, λ, σ, ω | 数理推导、算法分析、学术论文 |
| **数学公式** | `pingfang`, `lifang`, `wuxian`, `yuedeng`, `budeng`, `zhengfu` | ², ³, ∞, ≈, ≠, ± | 上标幂次、极限推导、误差区间 |
| **推导符号** | `suoyi`, `yuanyin` | ∴, ∵ | 逻辑推导、几何与代数证明 |
| **温度与单位** | `sheshidu` | ℃ | 临床病历、温度与气象记录 |
| **货币符号** | `rmb`, `dollar`, `ouyuan`, `bang` | ¥, $, €, £ | 财务报表、跨境电商、汇率记录 |
| **统计符号** | `baifenbi`, `qianfenbi` | %, ‰ | 数据分析、年化利率、千分比统计 |
| **常用图形** | `dui`, `cuo`, `sanjiao`, `wujiaoxing`, `lingxing` | √/✔, ×/✖, ▲/△, ★/☆, ◆/◇ | 审核确认、待办清单、等级评定 |
| **方向箭头** | `jiantou`, `xiangyou`, `xiangzuo`, `xiangshang`, `xiangxia` | →, ←, ↑, ↓ | 流程指引、状态流转、导航指示 |
| **法律序号** | `jiefu`, `duanluo`, `xuhao`, `yuanquan` | §, ¶, ①~⑩, ①~⑤ | 法律条款、条文结构、要点编排 |
| **社交表情** | `haha`, `xixi`, `zan`, `xin`, `ku`, `ok`, `daniu`, `doge` | 😄/😂, 😆, 👍, ❤️, 😭, 👌, 🐂, 🐶 | 微信日常聊天、社群互动、点赞 |
| **动态日期** | `rq`, `sj`, `xq` | 2026年9月23日, 20:30, 星期三 | 自动获取系统当前日期、时间与星期 |

### 4. 常用高频词保障与怪词/生僻词治理速查

| 拼音输入 | 优化后首选与前列候选 | 优化前常见痛点与怪词现象 | 治理机制与保障策略 |
| :--- | :--- | :--- | :--- |
| `de` | **1. 的  2. 得  3. 地  4. 德  5. 登** | 次选（第 2 候选）常年被生硬英文 `de` 霸占 | 单音节英文次选消除，原始英文沉底 |
| `ge` | **1. 个  2. 各  3. 歌  4. 割  5. 格** | 次选被生硬英文 `ge` 霸占，打字极易误选 | 单音节英文次选消除，高频汉字占满首屏 |
| `da` | **1. 大  2. 打  3. 达  4. 答  5. 搭** | 次选被生硬英文 `da` 抢占 | 单音节英文次选消除，纯正地道中文直出 |
| `dian` | **1. 点  2. 电  3. 店  4. 典  5. 垫** | 康熙部首冷字 `丶` 抢占首选或高位 | GB2312 一级字保障，部首生僻字符重度降权 |
| `cang` | **1. 藏  2. 仓  3. 苍  4. 舱  5. 沧** | 模糊音插队将翘舌音 `常`（chang）挤入高位 | 单音节严格禁用模糊音插队，精准锁定声韵母 |
| `cao` | **1. 草  2. 操  3. 曹  4. 槽  5. 糙** | 模糊音插队将翘舌音 `超`（chao）挤入高位 | 单音节严格禁用模糊音插队，精准锁定声韵母 |
| `zenmeyang` | **1. 怎么样  2. 怎样  3. 怎么** | 候选列表末尾冒出生僻怪字 `谮` | 同音候选过滤生僻字，强制限定 GB2312 一级字 |
| `kaifa` | **1. 开发  2. 开发者  3. 开放** | 词典生僻两字专名抢占首选 | 降低生僻专名词典加成，生活高频词稳居首位 |
| `weishime` | **1. 为什么** | 提示无此拼音或拼凑生僻散字 | 口语变音别读（`shime` -> `shenme`）智能归一化 |
| `nh` | **1. 你好** | 仅显示散字或偏僻词 | 问候高频简拼直出保护 |
| `xa` | **1. 西安** | 英文前缀联想 `xanadu` 或散字切分 | 零声母城市简拼直出，抑制低频长英文干扰 |

### 5. 质量与性能说明

此前的商业输入法评分表缺少可复核的同条件测量，已撤下；目前不宣称固定的对标达成率、超越商业输入法或零延迟。已实施能力、直接测量条件和剩余边界见[升级路线图](https://github.com/WgSoLg/ModernIME/blob/535fbb3df9f78de553584e6d00d2bdc29ba7dacc/docs/%E5%85%A8%E9%9D%A2%E5%8D%87%E7%BA%A7%E5%AE%A1%E8%AE%A1%E4%B8%8E%E8%B7%AF%E7%BA%BF%E5%9B%BE-2026-11-08.md)。版本化质量语料及跨应用桌面综合验收仍在推进，局部构建和检查通过不代表整体产品验收完成。

### 拼音内部音节歧义

全拼保留 `xian / xi'an`、`jie / ji'e` 等合理内部拆音，不必先手动输入隔音符才能召回多音节词。对于相同完整击键，已收录词与单字按可比较的位置先验竞争，继续保留常用原生首字保护和个人学习。当前模型下 `xian` 默认“先”首选、“西安”第2，重复选择后可学为首选；`xianren` 可输入“西安人”，选取前缀“西安”仍保留 `ren`。需要明确拆音时仍可使用隔音符。

v0.2.1 输入改进：离线独立语境模型只调整当前前文与候选首词的衔接，保留系统主模型的简拼、句内解码及个人学习。前文最多32字符、每位置保留4种分词；“气球”后`chongqi`与“他的”后`shenqing`在空学习库分别首选“充气”“神情”。模型缺失时回退原系统模型，关闭上下文或学习时停用语境评分。附加模型约39MiB，当前诊断进程峰值内存约增加36MiB；不代表所有语境均能正确判断。

单字也可利用明确语境，例如“我们去公”后输入`yuan`首选“园”。退格留字学习结算后继续保留当前有效前文，Qt6/X11中删去“公园”的“园”再输入可正确补回；无上下文时保留原单字排序。

### 候选质量诊断与回放

开发构建可开启 `MODERNIME_BUILD_TOOLS=ON`，增量编译 `modernime_pinyin_diagnose`。例如（将构建路径换成自己的目录）：

```bash
cmake -S . -B build/dev -DMODERNIME_BUILD_LIBIME_PINYIN=ON -DMODERNIME_BUILD_TOOLS=ON
cmake --build build/dev --target modernime_pinyin_diagnose -j4
build/dev/tools/modernime_pinyin_diagnose --input chongqi --expected 充气 --pinyin "chong'qi" --before 气球
python3 tools/replay_pinyin_quality.py --binary build/dev/tools/modernime_pinyin_diagnose --output build/质量回放
```

单例输出JSON，包含实际切分、词典完整词条查找、混排前评分、最终名次/来源/消费范围、上下文开关对照；`--scheme xiaohe|ziranma`使用双拼，`--learn 5`通过实际选择重复学习，再用新会话观察最终排序。工具使用临时个人词典与学习库，不修改日常数据。默认词典/模型来自系统，扩展与热词明确使用本次构建产物，可用`--dictionary/--model/--context-model/--extension/--hotwords`指定；独立语境模型默认使用本次构建产物，其实际加载路径与摘要也写入回放记录。

回放使用版本化的`data/pinyin/候选质量-v1.tsv`，输出`环境.json`、`汇总.json`和`候选诊断.jsonl`，记录二进制、词典、模型及LibIME运行库的SHA-256，并分别呈现解析、词典、分词、语言模型、上下文和用户词频证据。命令退出0仅表示测量完成，未达标目标始终保留在汇总中；这些定向样本不代表总体准确率。未进入首批不等于词库不存在，整句不在词典中也不等于缺词；单次耗时包含诊断采集，不是桌面按键到像素延迟。目前记录实际时钟，尚未提供固定时钟重放。

## Wayland 与会话说明

X11 会话使用 ModernIME 自绘候选栏，靠近屏幕底部会向上翻。GNOME Wayland 使用项目附带的 ModernIME Input Panel 扩展，在光标旁显示输入法绘制的同一套候选栏；配色、轮廓与间距到「外观」调整。其他 Wayland 桌面是否采用自绘外观取决于桌面与 Fcitx5。不要强制指定 `-u modernime-ui`：X11 弹窗不能跨 Wayland 应用定位。遇到系统候选框或面板未生效，请在「维护」查看运行详情。

Ubuntu 24.04 / GNOME 46 的隔离桌面已验证原生 GTK、Qt 5.15 Wayland、Chrome 157 原生 Wayland 和系统概览搜索通过实际按键上屏中文；概览搜索支持在表情后插入中文而不破坏已有字符。Chrome 使用 `--ozone-platform=wayland --enable-wayland-ime --wayland-text-input-version=3`，Fcitx 的 IBus 前端需启用。随项目提供的扩展现会在 GNOME 46 新输入连接建立后恢复已有输入焦点及输入框类型；已验证先打开浏览器、再启动输入法时无需重新聚焦即可输入中文，密码框仍保持原始输入。该恢复适配仅针对 GNOME 46；扩展更新仍需重新登录加载。跨应用验证与限制记录在[升级路线图](https://github.com/WgSoLg/ModernIME/blob/535fbb3df9f78de553584e6d00d2bdc29ba7dacc/docs/%E5%85%A8%E9%9D%A2%E5%8D%87%E7%BA%A7%E5%AE%A1%E8%AE%A1%E4%B8%8E%E8%B7%AF%E7%BA%BF%E5%9B%BE-2026-11-08.md)，不代表所有应用版本和显示配置均已验证。

概览搜索现在共用 GNOME 原生异步输入链路，扩展只负责候选面板和菜单，不再同步拦截搜索框按键或自行插入提交文本。概览搜索与上述 Wayland 浏览器均需要 Fcitx 的 IBus 前端；若曾手动禁用，请在 Fcitx 附加组件中重新启用。GNOME 46 已验证空格及实际鼠标选词、表情后的中文插入和退出概览后的面板隐藏。

GNOME 原生 Chrome 已验证在组合输入期间从100%屏幕移至150%屏幕：候选面板跟随合成器提供的光标位置，完整留在目标屏内，移动后可继续提交。Qt 5 在本次环境使用应用自身的候选窗口，也完成了跨屏后的输入；其外观不等同于 GNOME 面板或 X11 自绘候选栏。

所有 ModernIME 自己的配置和数据都保存在当前用户目录下，不修改系统其他输入法：

```text
${XDG_CONFIG_HOME:-$HOME/.config}/modernime/
${XDG_DATA_HOME:-$HOME/.local/share}/modernime/
```

`libime-bin` 提供构建内置离线拼音词典和语境模型所需的 `libime_pinyindict`、`libime_slm_build_binary`，全新 Debian/Ubuntu 环境需与开发库一起安装。语境模型源数据随仓库提供，构建不额外联网下载。

## 自定义安装位置

可以通过环境变量指定用户前缀和构建目录：

```bash
MODERNIME_PREFIX="$HOME/.local/modernime" \
MODERNIME_BUILD_DIR="$HOME/.cache/modernime-build" \
./install.sh
```

自定义安装后，设置客户端路径、桌面入口和卸载清单都会使用该前缀。安装器在启动环境、会话环境文件和自启入口中配置 `FCITX_ADDON_DIRS` 与 `XDG_DATA_DIRS`，让 Fcitx 同时发现插件和输入法元数据；设置客户端重载也会根据实际可执行文件位置补齐这些路径。`MODERNIME_CONFIG_HOME` 和 `MODERNIME_DESKTOP_DIR` 可分别隔离会话配置与桌面目录，`MODERNIME_SKIP_FCITX_RESTART=1` 可禁止重启当前输入法。

配置目录不同于 `$HOME/.config` 时，默认不修改 `$HOME/.xprofile`。需要同步指定的会话文件时可设置 `MODERNIME_XPROFILE_FILE=/path/to/profile`；`MODERNIME_SKIP_XPROFILE=1` 可完全跳过。安装清单记录实际路径与生成块，重装和卸载保留被修改的块及文件中的其它用户内容。卸载会使用记录的路径，无需再次设置会话文件参数。

## 版本升级与版本回退指南

### 1. Ubuntu / Debian (DEB 原生包)

- **升级**：下载与当前操作系统版本及架构严格匹配的 DEB 包（`ubuntu24.04` / `ubuntu26.04` / `debian13` / `debian12`），使用 APT 执行事务升级以自动校验并补齐可能的新依赖：
  ```bash
  sudo apt-get install --reinstall ./modernime_<new_version>_<arch>_<distro>.deb
  ```
  升级完成后，在当前用户桌面会话中执行 `modernime-session-init` 或重载输入法：
  ```bash
  fcitx5-remote -r
  ```
- **回退**：下载历史版本的 DEB 包，通过 `--allow-downgrades` 参数安全回退：
  ```bash
  sudo apt-get install --allow-downgrades ./modernime_<old_version>_<arch>_<distro>.deb
  ```

### 2. Fedora / openEuler (RPM 原生包)

- **升级**：使用 DNF 或 `rpm -Uvh` 执行同名包原子升级（**切勿使用 `rpm -ivh`**，避免同名多版本冲突）：
  ```bash
  sudo dnf upgrade ./modernime-<new_version>-1.<distro>.<arch>.rpm
  # 或使用 rpm:
  # sudo rpm -Uvh ./modernime-<new_version>-1.<distro>.<arch>.rpm
  ```
  安装后以普通桌面用户身份运行 `modernime-session-init` 刷新环境与会话。
- **回退**：使用 DNF 或 `rpm --oldpackage` 回退到指定旧版本：
  ```bash
  sudo dnf downgrade ./modernime-<old_version>-1.<distro>.<arch>.rpm
  # 或使用 rpm:
  # sudo rpm -Uvh --oldpackage ./modernime-<old_version>-1.<distro>.<arch>.rpm
  ```

### 3. Arch Linux / Manjaro (Pacman 原生包)

- **升级**：通过 `sudo pacman -Syu modernime` 或本地签名包升级：
  ```bash
  sudo pacman -U ./modernime-<new_version>-1-x86_64.pkg.tar.zst
  ```

### 3. 便携绿色包 (Portable Tarball) 与源码安装

- **升级**：解压新版本压缩包后直接运行 `./install.sh`。安装器具备暂存完整性校验、旧版 v0.1.6 扁平插件目录自动迁移，并在每次升级前使用在线 SQLite WAL Checkpoint + Backup API（含 `PRAGMA integrity_check` 校验）及 LMDB 备份机制，自动将用户自适应学习数据库完整备份至 `~/.local/share/modernime/learning.sqlite3.backup-<timestamp>` 与 `learning.lmdb.backup-<timestamp>`。用户自定义词典（`user-dictionary.txt`）和个性化配置会被严格保护，哈希保持不变。
- **回退**：解压旧版本便携包或切换到旧版本源码标签，运行 `./install.sh` 重新部署程序，保留当前学习、词典与配置。如需主动恢复自动备份，先退出 Fcitx5 和设置客户端，再运行 `modernime-data-guard --restore --backup-dir '完整备份目录'`；例如选用 `~/.local/share/modernime/backups/<timestamp>`，自定义数据路径时沿用原来的环境变量。此操作会恢复该备份包含的数据与设置；工具会先校验备份中的数据库、词典及配置，发现损坏即拒绝写入。
- **安装渠道切换注意**：系统已通过 DEB 或 RPM 原生包安装时，请勿使用 `sudo ./install.sh /usr` 强制覆盖系统前缀；如需切换至便携包或源码构建版，请先通过系统包管理器（`apt remove` / `dnf remove`）卸载原生包，或使用非 root 默认用户前缀（`~/.local`）部署。

## 卸载

在仓库目录执行：

```bash
./uninstall.sh
```

卸载脚本根据安装清单移除 ModernIME 自己安装的文件，并保留桌面目录中的其他文件。环境文件、自启入口和桌面快捷方式会保留安装时的内容快照；如果文件被用户修改过，重装和卸载会保留它并提示手动处理。卸载会继续清理其它未修改的产物，并保留清单供处理后再次运行。没有所有权快照的旧安装文件会按未托管文件保护。

源码和便携卸载还会先清理当前用户未修改的受管 GNOME 扩展，并仅撤销 ModernIME 曾申请、且用户未改变的启用状态。设置恢复失败会停止卸载，保留程序和记录供正确用户会话中重试；被用户修改的扩展及其记录会保留。启用状态查询需要匹配的 GNOME 会话，离线卸载不能假报已恢复。新面板所有权记录位于配置目录 `modernime/session-managed-files/modernime-panel.json`；旧版 `gnome-extension.json` 继续用于旧副本的迁移、卸载和渠道转移。

如果用户已手动删除副本，清理命令会释放旧记录，并明确保留无法确认归属的 GNOME 启用设置。渠道迁移在目标包验证成功后交接受管副本的所有权，不在包事务中先删除扩展；包安装失败保留原副本与启用状态。交接失败会保留恢复助手并给出命令，应先完成交接再初始化目标会话。

DEB/RPM 包管理器不遍历用户主目录。若需要同时移除此用户的受管扩展，请在卸载系统包**之前**以普通桌面用户运行：

```bash
modernime-session-init --remove-gnome-extension
```

此命令只处理扩展，不重启 Fcitx5、不改其他会话配置。包已移除时可从源码运行 `MODERNIME_PREFIX=/usr ./scripts/modernime-session-init --remove-gnome-extension`，并沿用安装时的配置/数据路径。旧版遗留的无记录副本仍由用户自行备份或移除；回退到尚无此保护的旧版时，须先备份扩展并避免运行旧版初始化脚本，旧程序不会遵守新记录。

已完成任务的过程报告与旧计划通过[历史资料索引](docs/历史资料索引.md)追溯；现行规范、接口和版本说明继续保留在 `docs/`。

## 版本更新记录

### v0.2.26（2026-12-27）

- 上一句和这句都以逗号结尾，不代表还要同一个同音词。换个输入框，输入法会重新参考眼前这句话；你在不同场合反复选过的说法，也不会只因换框就失去作用。
- 长句中遇到分词歧义，会复核已有的整句备选，不再只对几个指定读音生效。打开「关于与更新」时，没有检查过就是「待检查」，不会误报失败。
- 不用卸载，也不用清空词库和学习记录。详见 [v0.2.26 发布说明](docs/releases/v0.2.26.md)。

### v0.2.25（2026-12-24）

- **打错之后继续打**：补足部分真实漏键、连击、相邻误键和连续错序；完善简全混拼及已学词召回，正确拼音和英文习惯保持。
- **网址和代码混输更顺手**：可整段编辑明确网址、邮箱和英文原文，英文标识符续数字、终端 IP 与时间输入更自然。
- **个人数据保护更稳妥**：修复撤销部分选词、英文完整删除反馈、词典热更新时旧候选、快捷短语备份还原、敏感文本框剪贴板及设置保存冲突等实际边界。
- 继续支持原有 Linux 平台和安装渠道；不需要先卸载或清空词库。详见 [v0.2.25 发布说明](docs/releases/v0.2.25.md)。

### v0.2.24（2026-12-24）

设置窗口和候选栏换上了素笺、宣纸、青瓷、松烟四种皮肤。你可以让它们跟着换色，也可以单独给候选栏留一套。窗口收窄时配色卡不再把界面顶宽，第一次保存个人词条也不必手动建目录。详见 [v0.2.24 发布说明](docs/releases/v0.2.24.md)。

- 通用安装包继续支持 Ubuntu 22.04 起的旧系统，Intel/AMD 和 ARM 电脑都能使用。v0.2.23 是未完成发行的标签；从 v0.2.22 直接升级即可。

### v0.2.22（2026-12-23）

Ubuntu 升到 26.04 后，原来的候选栏、皮肤和字号都能继续用。简拼 `nh` 还是「你好」排第一，整句连打、翻页和鼠标选词也沿用原来的习惯。24.04 继续支持，升级不用重配词库。详见 [v0.2.22 发布说明](docs/releases/v0.2.22.md)。

### v0.2.21（2026-12-23）

新增 Ubuntu 26.04 原生 DEB、独立 APT 套件和 GNOME Shell 50 候选面板支持，继续支持 24.04。详见 [v0.2.21 发布说明](docs/releases/v0.2.21-发布说明.md)。

### v0.2.20（2026-12-18）

- **打字更跟手、后台更轻量省电**：全面优化长句、简拼与纠错连打响应及候选翻页流畅度，明显降低输入法常驻内存并减少空闲后台唤醒；拆字查字与按笔画找字改为按需开启。
- **五套主题皮肤与单层七栏设置焕新**：重设「极简白」「墨玉」「宣纸」「曜石」「暮紫」界面与候选栏配色，设置中心改为单层七栏导航并优化操作流畅度与跨背景适配。
- **双拼、纠错与数据保护更稳妥**：修复超长拼音连打偶发卡顿与小鹤/自然码双拼下 `v` 键误触发，完善双拼模糊音出词、临时英文与标点细节，并在剪贴板收藏文件异常时优先保护原数据。
- 详见 [v0.2.20 发布说明](docs/releases/v0.2.20-发布说明.md)。

### v0.2.19（2026-12-03）

- 设置界面全面焕新：调整选项后自动生效无需手动保存，新增「跟随系统」深浅色主题、候选栏配色色卡网格与工作台「随手试打」体验区，并精简维护页移除用不到的「应用诊断」。
- 桌面托盘菜单支持一键「切换中英文」「切换中文标点」「切换简繁体」及直达常用设置页面，同时修复切换分页残留焦点框等细节问题。
- 详见 [v0.2.19 发布说明](docs/releases/v0.2.19-发布说明.md)。

### v0.2.18（2026-11-27）

- 完成全链路深度修复：精准保护 `daan`/`hunan`/`jinan` 等合法拼音切分、修正中英混输后标点与 `Ctrl+[`/`Ctrl+]` 不漏发、完善双拼边界及 Shift 短按与连发防误触。
- 新增候选栏滚轮翻页与选中胶囊边缘命中、修复零宽/零高光标跟随并扩展 Kimpanel 至 GNOME 45–49；强化密码管理器剪贴板避让、WAL/LMDB/备份稳健性及设置客户端异步生命周期。
- 详见 [v0.2.18 发布说明](docs/releases/v0.2.18-发布说明.md)。

### v0.2.17（2026-11-21）

- 补充合法音节介韵母漏键与「漏键+前后鼻音模糊音」复合纠错支持，同时以合法音节守门保护正常正音词首选与常规零额外开销。
- 详见 [v0.2.17 发布说明](docs/releases/v0.2.17-发布说明.md)。

### v0.2.16（2026-11-20）

- 新增拼音智能纠错（全拼漏键、音节内换位及邻键误触容错）与预编辑分隔符 `'` 动态重排，始终保留原始输入字母与手动 `'`。
- 设置客户端「输入习惯 → 拼音与状态」新增“拼音智能纠错”与“预编辑自动分词”开关，支持搜索直达与配置热生效。
- 详见 [v0.2.16 发布说明](docs/releases/v0.2.16-发布说明.md)。

### v0.2.15（2026-11-18）

- 修复含大写字母输入时的候选混入问题，优先保留纯英文候选与真正的中英混排词汇。
- 修复大写入串、单字优先级恢复、长句与常见搭配排序、左右方向键选词及无上下文配对标点输入。
- **详见 [v0.2.15 发布说明](docs/releases/v0.2.15-发布说明.md)。**

<details>
<summary>历史版本归档（v0.2.14 及更早版本，详见 docs/releases/）</summary>

- **v0.2.14（2026-11-14）**：部分候选与筛选学习提权、清空世代隔离、学习记录面板与官网展示更新（[发布说明](docs/releases/v0.2.14-发布说明.md)）
- **v0.2.13（2026-11-14）**：中英排序与学习管理、离线词库包、备份恢复、旧版 Fcitx5/GLib 构建兼容（[发布说明](docs/releases/v0.2.13-发布说明.md)）
- **v0.2.9（2026-11-12）**：七套客户端主题、简约/标准/质感三档候选栏风格（[发布说明](docs/releases/v0.2.9-发布说明.md)）
- **v0.2.8（2026-11-12）**：会话异常退出有限重启与激活状态恢复（[发布说明](docs/releases/v0.2.8-发布说明.md)）
- **v0.2.7（2026-11-12）**：更新说明阅读体验与概览交互改进（[发布说明](docs/releases/v0.2.7-发布说明.md)）
- **v0.2.5（2026-11-11）**：快捷短语、临时英文、拆字查字、计算器、符号搜索收藏与成对标点（[发布说明](docs/releases/v0.2.5-发布说明.md)）
- **v0.2.3（2026-11-10）**：客户端动效、焦点边框、原生更新与证书目录延迟加载兼容（[发布说明](docs/releases/v0.2.3-发布说明.md)）
- **v0.2.1（2026-11-09）**：独立离线语境模型、冷启动同音词与单字排序优化（[发布说明](docs/releases/v0.2.1-发布说明.md)）
- **v0.2.0（2026-11-09）**：小鹤与自然码双拼、可配置模糊音、中性浅色设置客户端与 Wayland 面板热更新（[发布说明](docs/releases/v0.2.0-发布说明.md)）
- **v0.1.25（2026-11-02）**：冷词混拼召回、LMDB 读取优化与图标修复（[发布说明](docs/releases/v0.1.25.md)）
- **v0.1.24（2026-10-30）**：单音节模糊音防污染、512 分片索引预建、200,000 词条 LMDB 零拷贝检索与事务安全安装（[发布说明](docs/releases/v0.1.24.md)）
- **v0.1.23（2026-10-25）**：简拼越组劫持修复、高频易错音内联提示与简拼部分消费修复（[发布说明](docs/releases/v0.1.23.md)）
- **v0.1.19（2026-10-22）**：GNOME Shell Overview 中文输入候选支持（`kimpanel@kde.org` 扩展）（[发布说明](docs/releases/v0.1.19.md)）
- **v0.1.18（2026-10-21）**：英文前缀补全重排、词典路径自愈与简拼技术词仲裁（[发布说明](docs/releases/v0.1.18.md)）
- **v0.1.17（2026-10-19）**：Ubuntu 22.04 基线兼容与签名构建发布（[发布说明](docs/releases/v0.1.17.md)）
- **v0.1.13（2026-10-15）**：候选链路模块化拆分、512 分片快照与在线发布门禁（[发布说明](docs/releases/v0.1.13.md)）
- **v0.1.11（2026-10-14）**：休眠衰减、前后鼻音容错与官方静态网站上线（[发布说明](docs/releases/v0.1.11.md)）
- **v0.1.10（2026-10-14）**：候选预览对齐、会话恢复与渠道更新（[发布说明](docs/releases/v0.1.10.md)）
- **v0.1.9（2026-10-12）**：Deb822 APT / RPM 签名在线仓库、GPG 轮换与渠道迁移工具
- **v0.1.8（2026-10-12）**：`PersonalEngine` LMDB 存储引擎、分段造词、以词定字与隐私防线
- **v0.1.0 – v0.1.7（2026-09-23 – 2026-10-11）**：ModernIME 首次发布、智能拼音容错引擎、ECDICT 释义候选、openEuler 适配与安装安全基线

</details>

---

## 核心算法演进与体验防退化规范

ModernIME 针对拼音切分、中英防抢占、艾宾浩斯时间遗忘衰减、光标上下文感知、分段自动造词、以词定字及超大容量个人词库管理，制定了严格的算法演进与体验保障底线。

每次更新输入法算法前，必须查阅：
📖 **[ModernIME 算法演进、打字体验与防退化规范手册](docs/ALGORITHM_EVOLUTION.md)**

该文档详细记录了每一项算法特性的数学模型、给用户实际打字体验带来的改变、以及“不可退化不变量矩阵”，确保后续每一次算法迭代绝不破坏、不覆盖历史积累的优秀体验。

官网维护、配色同步检查与部署说明见 [官网开发说明](website/开发说明.md)。

## 开源协议与第三方致谢

ModernIME 采用复合开源许可证发布（整包 SPDX 标识：`LGPL-2.1-or-later AND MIT AND CC-BY-3.0`）：

- **ModernIME 自有源码、插件、设置客户端、脚本与文档**：采用 **GNU Lesser General Public License v2.1 or later (`LGPL-2.1-or-later`)**，完整许可正文见 [LICENSE](LICENSE)。
- **第三方词库、语言模型、拆字/笔画数据与扩展组件**：完整版权声明、上游提交哈希、修改说明及各上游许可证文本见 [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md)，分项明细见：
  - 离线拼音知识库、英文释义词典与 LibIME 语境模型：[data/pinyin/THIRD_PARTY_NOTICES.md](data/pinyin/THIRD_PARTY_NOTICES.md)
  - 离线拆字与笔画筛选数据：[data/components/数据来源与许可.md](data/components/数据来源与许可.md)
  - Debian DEP-5 版权清单：[packaging/debian/copyright](packaging/debian/copyright)

## 故障排查

- CMake 提示找不到 `Fcitx5Core`、`LibIMEPinyin`、`libime_pinyindict`、`libime_slm_build_binary` 或 GTK3：确认已安装上面的开发包，然后重新执行 `./install.sh`；
- `fcitx5-remote` 没有输出：没有输入焦点时 `-n` 可为空；先运行 `fcitx5-remote` 检查状态，在普通用户的图形与 DBus 会话中执行 `modernime-session-init` 恢复启动和配置。仍失败时从终端运行 `fcitx5 -D` 查看启动诊断；
- 设置客户端找不到：直接运行 `~/.local/bin/modernime-settings`，并确认 `~/.local/share/applications/modernime-settings.desktop` 存在；
- 在 SSH、容器或无桌面的终端安装：这是受支持的，安装脚本会跳过 Fcitx5 自动启动；回到图形会话后手动启动 Fcitx5 即可。
