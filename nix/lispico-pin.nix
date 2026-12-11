rec {
  commit = "9e5e9be0db8026a3a04324a734dc543025eb5b90";
  hash = "sha256:06mk1v12mxk04a77h8gfirkpidyx38ik2za8hg09k6y765rk0ra9";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
