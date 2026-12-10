rec {
  commit = "b2561cafa313a6b88f6f7aca251ff01f2bdb63da";
  hash = "sha256:0cq5sbidzhg4x4f1v3gb8bjqdpr0hvs3r9ssifrsixjaai1jinhk";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
