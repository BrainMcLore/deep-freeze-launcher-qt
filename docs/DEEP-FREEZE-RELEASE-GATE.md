# Microsoft sign-in and release status

The launcher uses only Microsoft's official device-code flow; there is no
browser OAuth callback or local listener. The user enters the code on the
official service page. Microsoft account sign-in does not bypass the Xbox
and Minecraft profile and licence checks.

In a generic checkout no Application ID is embedded. Build and staged
synthetic QA must not contact live account providers. The owner confirmed
public use of the project's same registered Application ID. This is not
approval to upload an untested or incomplete binary, does not waive platform
terms, and does not replace verification of the exact official build. The
technical and privacy release gates are in release/GATES.md.

The approved maintainer must provide final publicly accessible Privacy and
Service Terms URLs in the Entra registration before public distribution.
Do not use somebody else's application registration or an unpublished
personal contact address. Device verification does not need an application
secret. Deletion/retention controls and account revocation are different.

See PRIVACY.md, SERVICE-TERMS.md, release/REPRODUCE-WINDOWS.md and
Microsoft's identity-platform developer terms.
