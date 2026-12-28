class Cdrive < Formula
  desc "Ultra-lightweight pure C99 Google Drive CLI"
  homepage "https://github.com/batuhantrkgl/CDrive"
  version "1.4.0"
  license "MIT"

  on_macos do
    if Hardware::CPU.arm?
      url "https://github.com/batuhantrkgl/CDrive/releases/download/v1.4.0/cdrive-darwin-arm64"
      sha256 "2edbcb1afca69553378091ac989ee207c98dd76b031153ec339fa166ba4e0b6b"
    else
      url "https://github.com/batuhantrkgl/CDrive/releases/download/v1.4.0/cdrive-darwin-x86_64"
      sha256 "a56f21fcb737822fa0ab8661759fc2733a82850985d2736f1cc14dfb0fa5a6d4"
    end
  end

  on_linux do
    if Hardware::CPU.arm? && Hardware::CPU.is_64_bit?
      url "https://github.com/batuhantrkgl/CDrive/releases/download/v1.4.0/cdrive-linux-arm64"
      sha256 "929953aab1211325c00dd4ce6dcd453eeccd40f5920326e285e03cf7ae0bd28b"
    elsif Hardware::CPU.intel? && Hardware::CPU.is_64_bit?
      url "https://github.com/batuhantrkgl/CDrive/releases/download/v1.4.0/cdrive-linux-x86_64"
      sha256 "544e5fc4cb14991c63485d5b7e69b6f26fde807679289363c16585e5597b3830"
    end
  end

  def install
    bin.install Dir["cdrive-*"].first => "cdrive"
  end

  test do
    assert_match "cdrive", shell_output("#{bin}/cdrive --no-color help")
  end
end
