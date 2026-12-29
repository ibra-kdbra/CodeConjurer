// Words that cannot be the name of a namespace.
#include "core/name.hpp"

#include <string>

namespace cgen {

namespace {

// The words are separated by single spaces.
constexpr std::string_view keywords =
    "alignas alignof and and_eq asm auto bitand bitor bool break case catch char char16_t "
    "char32_t char8_t class co_await co_return co_yield compl concept const const_cast "
    "consteval constexpr constinit continue decltype default delete do double dynamic_cast else "
    "enum explicit export extern false float for friend goto if import inline int long module "
    "mutable namespace new noexcept not not_eq nullptr operator or or_eq private protected "
    "public register reinterpret_cast requires restrict return short signed sizeof static "
    "static_assert static_cast struct switch template this thread_local throw true try typedef "
    "typeid typename typeof typeof_unqual union unsigned using virtual void volatile wchar_t "
    "while xor xor_eq ";

// "std" belongs to the library, "main" to the program, and the last three are macros that GCC
// and Clang define to 1 in their default mode.
constexpr std::string_view special = "std main linux unix i386 ";

// Functions, structures, variables and macros that the headers of C, C++ and POSIX declare
// outside of a namespace. The list was made with GCC 13, Clang 18 and glibc 2.39: together with
// is_reserved_kind below it covers every name for which "namespace NAME {}" does not compile
// after all these headers.
constexpr std::string_view global_names =
    "a64l abort abs accept accept4 access acct acos acosf acosh acoshf acoshl acosl addrinfo "
    "addseverity adjtime aio_cancel aio_error aio_fsync aio_init aio_read aio_return aio_suspend "
    "aio_write aiocb aioinit alarm aligned_alloc alloca alphasort arc4random arc4random_buf "
    "arc4random_uniform asctime asin asinf asinh asinhf asinhl asinl asprintf at_quick_exit atan "
    "atan2 atan2f atan2l atanf atanh atanhf atanhl atanl atexit atof atoi atol atoll basename "
    "bcmp bcopy bind bind_textdomain_codeset bindresvport bindresvport6 bindtextdomain brk "
    "bsearch btowc bzero c16rtomb c32rtomb c8rtomb cabs cabsf cabsl cacos cacosf cacosh cacoshf "
    "cacoshl cacosl calloc canonicalize canonicalize_file_name canonicalizef canonicalizel carg "
    "cargf cargl casin casinf casinh casinhf casinhl casinl catan catanf catanh catanhf catanhl "
    "catanl catclose catgets catopen cbrt cbrtf cbrtl ccos ccosf ccosh ccoshf ccoshl ccosl ceil "
    "ceilf ceill cexp cexpf cexpl cfgetispeed cfgetospeed cfmakeraw cfsetispeed cfsetospeed "
    "cfsetspeed chdir chmod chown chroot cimag cimagf cimagl clearenv clearerr clock "
    "clock_adjtime clock_getcpuclockid clock_getres clock_gettime clock_nanosleep clock_settime "
    "clog clog10 clog10f clog10l clogf clogl clone close close_range closedir closefrom closelog "
    "cmsghdr confstr conj conjf conjl connect copy_file_range copysign copysignf copysignl cos "
    "cosf cosh coshf coshl cosl cpow cpowf cpowl cproj cprojf cprojl creal crealf creall creat "
    "crypt csin csinf csinh csinhf csinhl csinl csqrt csqrtf csqrtl ctan ctanf ctanh ctanhf "
    "ctanhl ctanl ctermid ctime cuserid daddl daemon daylight dcgettext dcngettext ddivl dfmal "
    "dgettext difftime dirent dirfd dirname div dl_find_object dladdr dladdr1 dlclose dlerror "
    "dlinfo dlmopen dlopen dlsym dlvsym dmull dngettext dprintf drand48 drand48_data drem dremf "
    "dreml dsqrtl dsubl dup dup2 dup3 duplocale dysize eaccess ecvt endgrent endhostent "
    "endnetent endnetgrent endorder endprotoent endpwent endrpcent endservent endusershell "
    "endutxent entry environ erand48 erf erfc erfcf erfcl erff erfl errno euidaccess execl "
    "execle execlp execv execve execveat execvp execvpe exit exp exp10 exp10f exp10l exp2 exp2f "
    "exp2l expf expl explicit_bzero expm1 expm1f expm1l f32addf128 f32addf32x f32addf64 "
    "f32addf64x f32divf128 f32divf32x f32divf64 f32divf64x f32fmaf128 f32fmaf32x f32fmaf64 "
    "f32fmaf64x f32mulf128 f32mulf32x f32mulf64 f32mulf64x f32sqrtf128 f32sqrtf32x f32sqrtf64 "
    "f32sqrtf64x f32subf128 f32subf32x f32subf64 f32subf64x f32xaddf128 f32xaddf64 f32xaddf64x "
    "f32xdivf128 f32xdivf64 f32xdivf64x f32xfmaf128 f32xfmaf64 f32xfmaf64x f32xmulf128 "
    "f32xmulf64 f32xmulf64x f32xsqrtf128 f32xsqrtf64 f32xsqrtf64x f32xsubf128 f32xsubf64 "
    "f32xsubf64x f64addf128 f64addf64x f64divf128 f64divf64x f64fmaf128 f64fmaf64x f64mulf128 "
    "f64mulf64x f64sqrtf128 f64sqrtf64x f64subf128 f64subf64x f64xaddf128 f64xdivf128 "
    "f64xfmaf128 f64xmulf128 f64xsqrtf128 f64xsubf128 f_owner_ex fabs fabsf fabsl faccessat fadd "
    "faddl fallocate fchdir fchmod fchmodat fchown fchownat fclose fcloseall fcntl fcvt fd_mask "
    "fd_set fdatasync fdim fdimf fdiml fdiv fdivl fdopen fdopendir feclearexcept fedisableexcept "
    "feenableexcept fegetenv fegetexcept fegetexceptflag fegetmode fegetround feholdexcept feof "
    "feraiseexcept ferror fesetenv fesetexcept fesetexceptflag fesetmode fesetround fetestexcept "
    "fetestexceptflag feupdateenv fexecve fflush ffma ffmal ffs ffsl ffsll fgetc fgetgrent "
    "fgetpos fgetpwent fgets fgetwc fgetws file_handle fileno finite finitef finitel flock "
    "flockfile floor floorf floorl fma fmaf fmal fmax fmaxf fmaximum fmaximum_mag "
    "fmaximum_mag_num fmaximum_mag_numf fmaximum_mag_numl fmaximum_magf fmaximum_magl "
    "fmaximum_num fmaximum_numf fmaximum_numl fmaximumf fmaximuml fmaxl fmaxmag fmaxmagf "
    "fmaxmagl fmemopen fmin fminf fminimum fminimum_mag fminimum_mag_num fminimum_mag_numf "
    "fminimum_mag_numl fminimum_magf fminimum_magl fminimum_num fminimum_numf fminimum_numl "
    "fminimumf fminimuml fminl fminmag fminmagf fminmagl fmod fmodf fmodl fmtmsg fmul fmull "
    "fnmatch fopen fopencookie fork fpathconf fpclassify fprintf fputc fputs fputwc fputws fread "
    "free freeaddrinfo freelocale freopen frexp frexpf frexpl fromfp fromfpf fromfpl fromfpx "
    "fromfpxf fromfpxl fscanf fseek fseeko fsetpos fsqrt fsqrtl fstat fstatat fstatvfs fsub "
    "fsubl fsync ftell ftello ftok ftruncate ftrylockfile ftw funlockfile futimens futimes "
    "futimesat fwide fwprintf fwrite fwscanf gai_cancel gai_error gai_strerror gai_suspend gaicb "
    "gamma gammaf gammal gcvt get_current_dir_name getaddrinfo getaddrinfo_a getc getchar getcpu "
    "getcwd getdate getdate_err getdelim getdents64 getdirentries getdomainname getdtablesize "
    "getegid getentropy getenv geteuid getgid getgrent getgrgid getgrnam getgrouplist getgroups "
    "gethostbyaddr gethostbyname gethostbyname2 gethostent gethostid gethostname "
    "getipv4sourcefilter getitimer getline getloadavg getlogin getnameinfo getnetbyaddr "
    "getnetbyname getnetent getnetgrent getopt getpagesize getpass getpayload getpayloadf "
    "getpayloadl getpeername getpgid getpgrp getpid getppid getpriority getprotobyname "
    "getprotobynumber getprotoent getpt getpw getpwent getpwnam getpwuid getresgid getresuid "
    "getrlimit getrpcbyname getrpcbynumber getrpcent getrusage gets getservbyname getservbyport "
    "getservent getsid getsockname getsockopt getsourcefilter getsubopt gettext gettid "
    "gettimeofday getuid getumask getusershell getutmp getutmpx getutxent getutxid getutxline "
    "getw getwc getwchar getwd glob glob_pattern_p globfree gmtime grantpt group group_filter "
    "group_member group_req group_source_req gsignal h_addr h_errno hcreate hdestroy herror "
    "hostent hsearch hsearch_data hstrerror htonl htons hypot hypotf hypotl iconv iconv_close "
    "iconv_open if_freenameindex if_indextoname if_nameindex if_nametoindex ifa_broadaddr "
    "ifa_dstaddr iface ifaddr ifc_buf ifc_req ifconf ifmap ifr_addr ifr_bandwidth ifr_broadaddr "
    "ifr_data ifr_dstaddr ifr_flags ifr_hwaddr ifr_ifindex ifr_map ifr_metric ifr_mtu ifr_name "
    "ifr_netmask ifr_newname ifr_qlen ifr_slave ifreq ilogb ilogbf ilogbl imaxabs imaxdiv "
    "in6_addr in6_pktinfo in6addr_any in6addr_loopback in_addr in_pktinfo index inet6_opt_append "
    "inet6_opt_find inet6_opt_finish inet6_opt_get_val inet6_opt_init inet6_opt_next "
    "inet6_opt_set_val inet6_option_alloc inet6_option_append inet6_option_find "
    "inet6_option_init inet6_option_next inet6_option_space inet6_rth_add inet6_rth_getaddr "
    "inet6_rth_init inet6_rth_reverse inet6_rth_segments inet6_rth_space inet_addr inet_aton "
    "inet_lnaof inet_makeaddr inet_net_ntop inet_net_pton inet_neta inet_netof inet_network "
    "inet_nsap_addr inet_nsap_ntoa inet_ntoa inet_ntop inet_pton initgroups initstate innetgr "
    "insque iovec ip6_mtuinfo ip_mreq ip_mreq_source ip_mreqn ip_msfilter ip_opts ipc_perm "
    "ipv6_mreq iruserok iruserok_af isalnum isalpha isascii isatty isblank iscanonical iscntrl "
    "isctype isdigit iseqsig isfdtype isfinite isgraph isgreater isgreaterequal isinf isinff "
    "isinfl isless islessequal islessgreater islower isnan isnanf isnanl isnormal isprint "
    "ispunct issignaling isspace isunordered isupper iswalnum iswalpha iswblank iswcntrl "
    "iswctype iswdigit iswgraph iswlower iswprint iswpunct iswspace iswupper iswxdigit isxdigit "
    "iszero itimerspec itimerval j0 j0f j0l j1 j1f j1l jmp_buf jn jnf jnl jrand48 kill killpg "
    "l64a labs lchmod lchown lcong48 lconv ldexp ldexpf ldexpl ldiv leaf lfind lgamma lgammaf "
    "lgammal linger link link_map linkat lio_listio listen llabs lldiv llogb llogbf llogbl "
    "llrint llrintf llrintl llround llroundf llroundl localeconv localtime lockf log log10 "
    "log10f log10l log1p log1pf log1pl log2 log2f log2l logb logbf logbl logf logl longjmp "
    "lrand48 lrint lrintf lrintl lround lroundf lroundl lsearch lseek lstat lutimes madvise "
    "malloc math_errhandling mblen mbrlen mbrtoc16 mbrtoc32 mbrtoc8 mbrtowc mbsinit mbsnrtowcs "
    "mbsrtowcs mbstowcs mbtowc memccpy memchr memcmp memcpy memfd_create memfrob memmem memmove "
    "mempcpy memrchr memset mincore mkdir mkdirat mkdtemp mkfifo mkfifoat mknod mknodat mkostemp "
    "mkostemps mkstemp mkstemps mktemp mktime mlock mlock2 mlockall mmap mmsghdr modf modff "
    "modfl mprotect mq_attr mq_close mq_getattr mq_notify mq_open mq_receive mq_send mq_setattr "
    "mq_timedreceive mq_timedsend mq_unlink mrand48 mremap msgbuf msgctl msgget msghdr msginfo "
    "msgrcv msgsnd msqid_ds msync munlock munlockall munmap name_to_handle_at nan nanf nanl "
    "nanosleep nearbyint nearbyintf nearbyintl netent newlocale nextafter nextafterf nextafterl "
    "nextdown nextdownf nextdownl nexttoward nexttowardf nexttowardl nextup nextupf nextupl nftw "
    "ngettext nice nl_catd nl_item nl_langinfo nrand48 ntohl ntohs obstack obstack_printf "
    "obstack_vprintf on_exit open open_by_handle_at open_memstream open_wmemstream openat "
    "opendir openlog optarg opterr optind optopt osockaddr passwd pathconf pause pclose perror "
    "pidfd_spawn pidfd_spawnp pipe pipe2 pkey_alloc pkey_free pkey_get pkey_mprotect pkey_set "
    "poll pollfd popen postorder pow powf powl ppoll pread preadv preadv2 preadv64v2 preorder "
    "printf prlimit process_madvise process_mrelease process_vm_readv process_vm_writev profil "
    "program_invocation_name program_invocation_short_name protoent pselect psiginfo psignal "
    "ptsname putc putchar putenv putgrent putpwent puts pututxline putw putwc putwchar pwrite "
    "pwritev pwritev2 pwritev64v2 qecvt qelem qfcvt qgcvt qsort quick_exit raise rand random "
    "random_data rawmemchr rcmd rcmd_af re_compile_fastmap re_compile_pattern re_match "
    "re_match_2 re_pattern_buffer re_registers re_search re_search_2 re_set_registers "
    "re_set_syntax re_syntax_options read readahead readdir readlink readlinkat readv realloc "
    "reallocarray realpath recv recvfrom recvmmsg recvmsg regcomp regerror regexec regfree "
    "remainder remainderf remainderl remap_file_pages remove remque remquo remquof remquol "
    "rename renameat renameat2 revoke rewind rewinddir rexec rexec_af rindex rint rintf rintl "
    "rlimit rmdir round roundeven roundevenf roundevenl roundf roundl rpcent rpmatch rresvport "
    "rresvport_af rusage ruserok ruserok_af s6_addr s6_addr16 sa_handler sa_sigaction sbrk scalb "
    "scalbf scalbl scalbln scalblnf scalblnl scalbn scalbnf scalbnl scandir scandirat scanf "
    "sched_get_priority_max sched_get_priority_min sched_getaffinity sched_getcpu sched_getparam "
    "sched_getscheduler sched_param sched_rr_get_interval sched_setaffinity sched_setparam "
    "sched_setscheduler sched_yield secure_getenv seed48 seekdir select sem_clockwait sem_close "
    "sem_destroy sem_getvalue sem_init sem_open sem_post sem_timedwait sem_trywait sem_unlink "
    "sem_wait sembuf semctl semget semid_ds seminfo semop semtimedop send sendmmsg sendmsg "
    "sendto servent setbuf setbuffer setdomainname setegid setenv seteuid setgid setgrent "
    "setgroups sethostent sethostid sethostname setipv4sourcefilter setitimer setjmp setlinebuf "
    "setlocale setlogin setlogmask setnetent setnetgrent setns setpayload setpayloadf "
    "setpayloadl setpayloadsig setpayloadsigf setpayloadsigl setpgid setpgrp setpriority "
    "setprotoent setpwent setregid setresgid setresuid setreuid setrlimit setrpcent setservent "
    "setsid setsockopt setsourcefilter setstate settimeofday setuid setusershell setutxent "
    "setvbuf shm_info shm_open shm_unlink shmat shmctl shmdt shmget shmid_ds shminfo shutdown "
    "si_addr si_addr_lsb si_arch si_band si_call_addr si_fd si_int si_lower si_overrun si_pid "
    "si_pkey si_ptr si_status si_stime si_syscall si_timerid si_uid si_upper si_utime si_value "
    "sigabbrev_np sigaction sigaddset sigaltstack sigandset sigblock sigcontext sigdelset "
    "sigdescr_np sigemptyset sigev_notify_attributes sigev_notify_function sigevent sigfillset "
    "siggetmask sighold sigignore siginterrupt sigisemptyset sigismember sigjmp_buf siglongjmp "
    "signal signbit signgam significand significandf significandl sigorset sigpause sigpending "
    "sigprocmask sigqueue sigrelse sigreturn sigset sigsetmask sigstack sigsuspend sigtimedwait "
    "sigval sigwait sigwaitinfo sin sincos sincosf sincosl sinf sinh sinhf sinhl sinl sleep "
    "snprintf sockaddr sockaddr_in sockaddr_in6 sockaddr_storage sockaddr_un sockatmark socket "
    "socketpair splice sprintf sqrt sqrtf sqrtl srand srand48 srandom sscanf ssignal st_atime "
    "st_ctime st_mtime stat statvfs statx statx_timestamp stderr stdin stdout stpcpy stpncpy "
    "strcasecmp strcasestr strcat strchr strchrnul strcmp strcoll strcpy strcspn strdup strerror "
    "strerrordesc_np strerrorname_np strfmon strfromd strfromf strfroml strfry strftime strlcat "
    "strlcpy strlen strncasecmp strncat strncmp strncpy strndup strnlen strpbrk strptime strrchr "
    "strsep strsignal strspn strstr strtod strtof strtoimax strtok strtol strtold strtoll strtoq "
    "strtoul strtoull strtoumax strtouq strverscmp strxfrm swab swprintf swscanf symlink "
    "symlinkat sync sync_file_range syncfs syscall sysconf syslog system sysv_signal tan tanf "
    "tanh tanhf tanhl tanl tcdrain tcflow tcflush tcgetattr tcgetpgrp tcgetsid tcp_ca_state "
    "tcp_cookie_transactions tcp_info tcp_md5sig tcp_repair_opt tcp_repair_window tcp_seq "
    "tcp_zerocopy_receive tcphdr tcsendbreak tcsetattr tcsetpgrp tdelete tdestroy tee telldir "
    "tempnam termios textdomain tfind tgamma tgammaf tgammal tgkill time timegm timelocal "
    "timer_create timer_delete timer_getoverrun timer_gettime timer_settime times timespec "
    "timespec_get timespec_getres timeval timex timezone tm tmpfile tmpnam tms toascii tolower "
    "totalorder totalorderf totalorderl totalordermag totalordermagf totalordermagl toupper "
    "towctrans towlower towupper trunc truncate truncf truncl tsearch ttyname ttyslot twalk "
    "tzname tzset u_char u_int u_long u_short ualarm ucred ufromfp ufromfpf ufromfpl ufromfpx "
    "ufromfpxf ufromfpxl uint ulong umask uname ungetc ungetwc unlink unlinkat unlockpt unsetenv "
    "unshare updwtmpx uselocale ushort usleep utimensat utimes utmp utmpx utmpxname utsname "
    "va_list valloc vasprintf vdprintf versionsort vfork vfprintf vfscanf vfwprintf vfwscanf "
    "vhangup vmsplice vprintf vscanf vsnprintf vsprintf vsscanf vswprintf vswscanf vsyslog "
    "vwprintf vwscanf wait wait3 wait4 waitid waitpid wcpcpy wcpncpy wcrtomb wcscasecmp wcscat "
    "wcschr wcschrnul wcscmp wcscoll wcscpy wcscspn wcsdup wcsftime wcslcat wcslcpy wcslen "
    "wcsncasecmp wcsncat wcsncmp wcsncpy wcsnlen wcsnrtombs wcspbrk wcsrchr wcsrtombs wcsspn "
    "wcsstr wcstod wcstof wcstoimax wcstok wcstol wcstold wcstoll wcstombs wcstoq wcstoul "
    "wcstoull wcstoumax wcstouq wcswcs wcswidth wcsxfrm wctob wctomb wctrans wctype wcwidth "
    "wmemchr wmemcmp wmemcpy wmemmove wmempcpy wmemset wordexp wordfree wprintf write writev "
    "wscanf y0 y0f y0l y1 y1f y1l yn ynf ynl ";

bool contains(std::string_view list, std::string_view word) {
    const std::string wanted = " " + std::string(word) + " ";
    return list.substr(0, wanted.size() - 1) == std::string_view(wanted).substr(1) ||
           list.find(wanted) != std::string_view::npos;
}

bool begins_with(std::string_view text, std::string_view beginning) {
    return text.substr(0, beginning.size()) == beginning;
}

bool ends_with(std::string_view text, std::string_view end) {
    return text.size() > end.size() && text.substr(text.size() - end.size()) == end;
}

// Whole groups of names: POSIX keeps some beginnings and the end _t for itself, and glibc has
// variants of its functions such as fopen64, sinf32x, strtod_l and getc_unlocked.
bool is_reserved_kind(std::string_view word) {
    if (ends_with(word, "_t") || begins_with(word, "pthread_") || begins_with(word, "posix_")) {
        return true;
    }
    for (const std::string_view end :
         {"_l", "_r", "_np", "_unlocked", "32", "32x", "64", "64x", "128"}) {
        if (ends_with(word, end)) {
            const std::string_view rest = word.substr(0, word.size() - end.size());
            if (contains(global_names, rest) || is_reserved_kind(rest)) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

bool is_reserved_identifier(std::string_view identifier) {
    return contains(keywords, identifier) || contains(special, identifier) ||
           contains(global_names, identifier) || is_reserved_kind(identifier);
}

}  // namespace cgen
