import CryptoKit
import Foundation

/// Mandatory request signing shared with jailpaniond.
/// Canonical string: METHOD \n PATH \n TIMESTAMP \n SHA256(body) (lowercase hex).
enum HMACSigner {
    static let timestampHeader = "X-Jailpanion-Timestamp"
    static let signatureHeader = "X-Jailpanion-Signature"

    static func canonicalRequest(method: String, path: String,
                                 timestamp: String, body: Data) -> String {
        let digest = SHA256.hash(data: body)
        let bodyHex = digest.map { String(format: "%02x", $0) }.joined()
        return "\(method)\n\(path)\n\(timestamp)\n\(bodyHex)"
    }

    static func sign(token: String, method: String, path: String,
                     timestamp: String, body: Data) -> String {
        let key = SymmetricKey(data: Data(token.utf8))
        let canonical = Data(canonicalRequest(method: method, path: path,
                                              timestamp: timestamp, body: body).utf8)
        let code = HMAC<SHA256>.authenticationCode(for: canonical, using: key)
        return code.map { String(format: "%02x", $0) }.joined()
    }

    static func headers(token: String, method: String, path: String,
                        body: Data = Data(), now: Date = Date()) -> [String: String] {
        let timestamp = String(Int64(now.timeIntervalSince1970))
        let signature = sign(token: token, method: method, path: path,
                             timestamp: timestamp, body: body)
        return [timestampHeader: timestamp, signatureHeader: signature]
    }

    static func signedQuery(token: String, method: String, path: String,
                            now: Date = Date()) -> String {
        let timestamp = String(Int64(now.timeIntervalSince1970))
        let signature = sign(token: token, method: method, path: path,
                             timestamp: timestamp, body: Data())
        return "timestamp=\(timestamp)&signature=\(signature)"
    }
}
