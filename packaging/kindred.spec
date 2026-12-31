Name:           kindred
Version:        0.2.0
Release:        1%{?dist}
Summary:        Face recognition for Linux logins with an infrared camera
# The program's own licence is still to be chosen. Models: YuNet MIT, SFace Apache-2.0.
License:        LicenseRef-Undecided AND MIT AND Apache-2.0
Source0:        kindred-%{version}.tar
ExclusiveArch:  x86_64
BuildRequires:  gcc make pam-devel libxcrypt-devel systemd-devel systemd-rpm-macros
Requires:       systemd pam
# Blood strips its own output.
%global debug_package %{nil}

%description
Kindred checks a face with an infrared camera, on this computer only. Together with a PIN or a security
key it can stand in for the password in sudo. Installing it changes nothing about logging in.

%prep
%setup -q
%build
make BLOOD="$BLOOD"
%install
make install BLOOD="$BLOOD" DESTDIR=%{buildroot} PREFIX=%{_prefix} LIBDIR=%{_libdir}

%pre
# The service must not share an account with a person or another program.
if getent passwd kindred >/dev/null && [ "$(getent passwd kindred | cut -d: -f6)" != /var/lib/kindred ]; then
    echo "There is already another account called kindred." >&2; exit 1
fi

%post
%systemd_post kindred.socket kindred-unlock.socket
%preun
%systemd_preun kindred-unlock.socket kindred.socket kindred.service
%postun
%systemd_postun kindred.service

%files
%{_bindir}/kindred
%{_bindir}/kindred-pin
%{_prefix}/libexec/kindred/
%{_prefix}/lib/pam.d/kindred-manage
%{_libdir}/security/pam_kindred.so
%{_datadir}/kindred/
%{_datadir}/licenses/kindred/
%{_datadir}/doc/kindred/
%{_unitdir}/kindred.*
%{_unitdir}/kindred-unlock*
%{_sysusersdir}/kindred.conf
%{_tmpfilesdir}/kindred.conf
%{_prefix}/lib/systemd/system-preset/80-kindred.preset
