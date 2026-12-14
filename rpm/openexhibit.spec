Name: openexhibit
Version: 0.1.0
Release: 4
Summary: Experimental ExHIBIT visual novel engine
License: MIT
BuildRequires: cmake
BuildRequires: gcc-c++
BuildRequires: pkgconfig(sdl2) >= 2.0.18
BuildRequires: pkgconfig(SDL2_ttf) >= 2.20.0
BuildRequires: pkgconfig(SDL2_mixer)

%description
Experimental SDL2 port. Game resources are supplied separately by the user.
Development package: desktop sandbox is disabled for external game data.

%prep
# Sources supplied by sfdk from the project tree.

%build
cmake -S . -B sailfish-build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=%{_prefix} -DOPENEXHIBIT_SAILFISH=ON
compile_start=$(date +%%s)
cmake --build sailfish-build --target OpenEXhibit -- %{?_smp_mflags}
echo "OpenEXhibit compilation: $(( $(date +%%s) - compile_start )) s"

%install
DESTDIR=%{buildroot} cmake --install sailfish-build

%files
%{_bindir}/OpenEXhibit
%{_bindir}/openexhibit-sailfish
%{_datadir}/applications/openexhibit.desktop
%{_datadir}/icons/hicolor/scalable/apps/openexhibit.svg
%{_datadir}/icons/hicolor/86x86/apps/openexhibit.png
%{_datadir}/icons/hicolor/108x108/apps/openexhibit.png
%{_datadir}/icons/hicolor/128x128/apps/openexhibit.png
%{_datadir}/icons/hicolor/172x172/apps/openexhibit.png
