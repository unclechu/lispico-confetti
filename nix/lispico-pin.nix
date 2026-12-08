rec {
  commit = "66c726378b512b77393f8fb195f9dd3de6398245";
  hash = "sha256:1lpg0280c8r95h5ngr0026s7dy22246p34rr0dxj50mhyvycwrpz";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
