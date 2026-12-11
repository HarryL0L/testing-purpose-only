Termux uses apt and dpkg for package management, similar to Ubuntu or Debian.

== Limitations ==

Termux does not support use of packages from the Debian, Ubuntu and other Linux distribution repositories. For this reason do not attempt put these ones into your sources.list or manually installing their .deb files. See [[Differences from Linux]] to learn why.

Additional restrictions:
* Only single architecture is supported at the moment. You can't have both 64 and 32 bit packages installed at the same time.
* Apt usage under root is restricted to prevent messing up ownership and SELinux labels on Android /data partition.
* Downgrading is not supported. In order to reclaim disk space, we do not keep history of package versions.

== Using the package manager ==

We strongly recommend to use a <code>pkg</code> utility instead of <code>apt</code> directly. It is a wrapper that performs a number of tasks:
* Provides command shortcuts. Use "pkg in" instead of "pkg install" or "apt install".
* Automatically runs "apt update" before installing a package if necessary.
* Performs some client side repository load-balancing by automatically switching mirrors on a regular basis. ''That is important to prevent us hitting quota limit on hosting.''
<br>
Installing a new package:

 pkg install package-name

It is highly recommended to upgrade existing packages before installing the new one. You can install updates by running this command:

 pkg upgrade

Additionally, we suggesting to check for updates at least once a week. Otherwise there is a certain risk that during package installation or upgrade you will encounter issues.

Removing the installed package:

 pkg uninstall package-name

This will remove package but modified configuration files will be left intact. If you want to remove them, use <code>apt purge</code> instead.

See below for additional supported commands:
{| class="wikitable"
|-
! Command
! Description
|-
| <code>pkg autoclean</code>
| Remove outdated .deb files from the cache.
|-
| <code>pkg clean</code>
| Remove all .deb files from the cache.
|-
| <code>pkg files <package></code>
| List files installed by specified package.
|-
| <code>pkg list-all</code>
| List all available packages.
|-
| <code>pkg list-installed</code>
| List currently installed packages.
|-
| <code>pkg reinstall <package></code>
| Re-install specified package.
|-
| <code>pkg search <query></code>
| Search package by query.
|-
| <code>pkg show <package></code>
| Show information about specific package.
|}

== Official repositories ==

The main Termux repository is accessible through https://packages.termux.org/apt/termux-main/.

We have some optional repositories which provide content on specific topic and can be enabled by installing packages with name ending in <code>-repo</code>.

List of current optional repositories:

{| class="wikitable"
|-
! Repository
! Command to subscribe to repository
|-
| [https://github.com/termux/game-packages game-packages]
| <code>pkg install game-repo</code>
|-
| [https://github.com/termux/science-packages science-packages]
| <code>pkg install science-repo</code>
|-
| [https://github.com/termux/termux-root-packages termux-root-packages]
| <code>pkg install root-repo</code>
|-
| [https://github.com/termux/x11-packages x11-packages] (Android 7+ only)
| <code>pkg install x11-repo</code>
|}

Packages for our official repositories are built from scripts located in [https://github.com/termux github.com/termux/] and are maintained and signed by member of the [https://github.com/orgs/termux/people Termux developer team]. Public keys for verifying signatures are provided in package <code>termux-keyring</code>. For more information about how the repositories are signed, see [[termux-keyring]].

The mirrors of Termux apt repositories are available. See up-to-date information about them [https://github.com/termux/termux-packages/wiki/Mirrors on Github].

You can pick a mirror by using utility <code>termux-change-repo</code>.

== Community repositories ==

In addition to the official repositories, there are repositories hosted by community members. You are welcome to host own Termux repository too.

You can create own repository by using [https://github.com/termux/termux-apt-repo termux-apt-repo] from the command line and [https://pages.github.com/ Github Pages] as hosting. Be aware that Github has a strict limit of 100 MB per file and if your repository exceeds total size of 1 GB, you might receive a polite email from GitHub Support requesting that you reduce the size of the repository. So if you have really big packages you may want to use a different hostings. Choose hostings according to filetypes, for example, videos can be hosted at https://YouTube.com or similar.

== Package requests ==

Packages can be requested at https://github.com/termux/termux-packages/issues. Note that your opened issue with request can be moved to another repository, like [https://github.com/termux/termux-root-packages termux-root-packages] or [https://github.com/termux/x11-packages x11-packages] if it is not suitable for the main repository.

Please ensure that you have read our [https://github.com/termux/termux-packages/blob/master/CONTRIBUTING.md#a-note-about-package-requests Packaging Policy].

=== Other package managers ===

Some programming languages have their own package managers. We tend not to package things installable with this ones due to issues when cross-compiling them in our build environment.

* [[Node.js|Node.js Package Management (npm)]]
* [[Perl|Perl Package Management (cpan)]]
* [[Python|Python Package Management (pip)]]
* [[Ruby|Ruby Package Management (gem)]]
* [[TeX_Live|TeX Live Package Management (tlmgr)]]
* [[Development_Environments#Rust|Rust Package Manager (Cargo)]]
= See Also =

* [[Backing up Termux]]
* [[Building packages]]