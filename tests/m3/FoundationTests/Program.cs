using System.Buffers.Binary;
using System.Collections.Concurrent;
using System.IO.Pipes;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.DualCamera;
using A0CameraStitcher.M3.Foundation.Hardware;

var tests = new (string Name, Func<Task> Run)[]
{
    ("source paths in stack traces are relative to the repository root", SourcePathsAreRelativeToRepositoryRootAsync),
    ("protocol serialization and rejection", ProtocolSerializationAndRejectionAsync),
    ("stitched seam navigation reads only an exact v2 manifest", StitchSeamNavigationManifestReaderAsync),
    ("operator review persists pending and accepted across restart", OperatorReviewPersistenceAsync),
    ("operator review rejects corrupt or conflicting records", OperatorReviewRejectionsAsync),
    ("named pipe fake agent roundtrip", NamedPipeRoundtripAsync),
    ("durable sequential success", DurableSequentialSuccessAsync),
    ("durable sequential pair stability completes 100 of 100", DurableSequentialPairStabilityAsync),
    ("live view stop failure is durable before capture", LiveViewStopFailureIsDurableAsync),
    ("partial failure preserves CAM-A and does not retry", PartialFailureAndNoRetryAsync),
    ("crash restart closes journal without recapture", CrashRestartRecoveryAsync),
    ("legacy acknowledgement journal compatibility remains fail-closed", LegacyAcknowledgementJournalAsync),
    ("WPF-facing service boundary stays simulated", WorkflowServiceBoundaryAsync),
    ("cross-coordinator ownership prevents duplicate capture", CrossCoordinatorOwnershipAsync),
    ("partial artifact restart terminates without capture", PartialArtifactRecoveryAsync),
    ("operator readiness requires safety and classifies correction", OperatorReadinessClassificationAsync),
    ("operator readiness exposes every blocking reason", OperatorReadinessBlockersAsync),
    ("operator action availability locks active workflows", OperatorActionAvailabilityAsync),
    ("operator integration slots stay blocked and always give a reason", OperatorIntegrationSlotsStayBlockedAsync),
    ("capture plans reject implicit or ambiguous camera topology", CapturePlanValidationAsync),
    ("durable single-camera plans capture only the selected alias", DurableSingleCameraSuccessAsync),
    ("single-camera failure is terminal and never retries", SingleCameraFailureAndNoRetryAsync),
    ("single-camera restart preserves the snapshotted plan", SingleCameraCrashRestartAsync),
    ("legacy v1 journal migrates as an explicit dual-camera plan", LegacyJournalMigratesAsDualAsync),
    ("single-camera readiness ignores only the inactive body", SingleCameraReadinessAsync),
    ("continuous hardware Live View v2 validates sessions and JPEG frames", ContinuousHardwareLiveViewV2Async),
    ("dual hardware Agent v2 reserves starts and queries one pair transaction", DualHardwareAgentV2RoundTripAsync),
    ("dual hardware Agent v2 accepts a safe additive capability", DualHardwareAgentV2AdditiveCapabilitiesAsync),
    ("dual hardware Agent v2 serializes and validates CaptureRecoveryOnly separately", DualHardwareCaptureRecoveryOnlyProtocolAsync),
    ("dual hardware Agent v2 reads the Agent's exact None binding invalidation wire encoding", DualHardwareCaptureRecoveryOnlyBindingInvalidationReasonWireFormatAsync),
    ("dual hardware Agent v2 rejects retry capability and mismatched journals", DualHardwareAgentV2NegativesAsync),
    ("dual binding accepts exactly two candidates", DualBindingCandidateCardinalityAsync),
    ("dual binding reaches Ready through the five operations", DualBindingFiveOperationsReachReadyAsync),
    ("dual binding Ready stays addressable until explicit capture activation", DualBindingActivationIsExplicitAsync),
    ("dual binding activation expires with its exact Agent process generation", DualBindingActivationExpiresWithProcessAsync),
    ("dual binding cancellation ends SDK state once and clears client state", DualBindingCancellationAsync),
    ("dual binding refuses duplicate candidate and alias assignments", DualBindingRefusesDuplicateAssignmentsAsync),
    ("dual binding shows one candidate Live View at a time", DualBindingShowsOneLiveViewAtATimeAsync),
    ("dual binding Live View refusals mirror Agent state", DualBindingLiveViewRefusalsMirrorAgentStateAsync),
    ("dual binding never reaches Ready with an unquiesced body", DualBindingQuiesceFailureNeverReachesReadyAsync),
    ("dual binding invalidation forces a re-binding with its reason", DualBindingTypedInvalidationForcesRebindAsync),
    ("dual binding refuses a session issued before an Agent restart", DualBindingRestartRefusesTheOldSessionAsync),
    ("dual binding re-binding starts clean and completes", DualBindingRebindStartsCleanAsync),
    ("dual binding previews are bounded and never truncated", DualBindingPreviewBoundsAsync),
    ("dual binding rejects foreign protocol envelopes", DualBindingRejectsForeignEnvelopesAsync),
    ("bound Live View codec shapes requests and rejects forged or malformed responses (#291)", DualBoundLiveViewCodecAsync),
    ("bound Live View opens, streams and closes one camera and reports the order of SDK steps (#291)", DualBoundLiveViewOpenStreamStopAsync),
    ("bound Live View never has two sources open and never switches implicitly (#291)", DualBoundLiveViewNeverHasTwoOpenAsync),
    ("bound Live View refusals: SDK failure invalidates, an empty frame does not, early refusals touch nothing (#291)", DualBoundLiveViewRefusalsAsync),
    ("bound Live View closed means a confirmed stop, and an unconfirmed stop blocks further starts (#291)", DualBoundLiveViewClosedMeansConfirmedAsync),
    ("bound Live View close sends nothing when nothing was ever opened (#291)", DualBoundLiveViewCloseSendsNothingWhenNeverOpenedAsync),
    ("bound Live View blocks capture activation until the stop is confirmed (#291)", DualBoundLiveViewBlocksActivationUntilStoppedAsync),
    ("bound Live View refuses the other host's marker and extra fields, and leaves binding operations alone (#291)", DualBoundLiveViewRejectsForeignMarkersAsync),
    ("bound Live View treats an exited Agent generation as a lost binding (#291)", DualBoundLiveViewExitedAgentAsync),
    ("WPD dual Agent codec reads and writes every accepted sample and the client writes them field for field (#351)", WpdCameraAgentProtocolTests.AcceptedSamplesAsync),
    ("WPD dual Agent codec reads every refusal sample as a typed refusal and refuses to write what the samples refuse (#351)", WpdCameraAgentProtocolTests.RefusalSamplesAsync),
    ("WPD dual Agent codec treats unknown, missing, repeated or out-of-range fields, paths and identifiers as violations (#351)", WpdCameraAgentProtocolTests.BrokenAnswersAreViolationsAsync),
    ("WPD dual Agent client sends one request per call, never retries or resends a press (#351)", WpdCameraAgentProtocolTests.ClientSendsOneRequestPerCallAndNeverRetriesAsync),
    ("WPD dual Agent client distrusts an Agent that breaks the agreement and still sends a stop (#351)", WpdCameraAgentProtocolTests.ClientDistrustsAnAgentThatBreaksTheAgreementAsync),
    ("WPD dual Agent client talks over a real named pipe with the server identity check (#351)", WpdCameraAgentProtocolTests.ClientTalksOverARealNamedPipeAsync),
    ("WPD dual v2 codec reads and writes every accepted sample and the client writes the requests byte for byte (#351)", WpdCameraAgentProtocolV2Tests.AcceptedSamplesAsync),
    ("WPD dual v2 codec reads every refusal sample as a typed refusal and refuses to write what the samples refuse (#351)", WpdCameraAgentProtocolV2Tests.RefusalSamplesAsync),
    ("WPD dual v2 client writes the hand step field for field and only for a movable camera (#351)", WpdCameraAgentProtocolV2Tests.StepRequestsAreWrittenFieldForFieldAsync),
    ("WPD dual v2 codec treats unknown, missing, repeated or out-of-range fields, other sentences, paths and identifiers as violations (#351)", WpdCameraAgentProtocolV2Tests.BrokenAnswersAreViolationsAsync),
    ("WPD dual v2 text rules are the v1 rules and name no camera alias in the composite display (#351)", WpdCameraAgentProtocolV2Tests.TextRulesAreTheV1RulesAndNameNoAliasAsync),
    ("WPD dual v1 codec and v2 codec refuse each other's answers (#351)", WpdCameraAgentProtocolV2Tests.V1CodecAndV2CodecRefuseEachOtherAsync),
    ("WPD dual v2 refusal sentences are the same list in both codecs (#351)", WpdCameraAgentProtocolV2Tests.RefusalDetailTableAsync),
    ("WPD dual v2 codec refuses a state read against a malformed alias list (#351)", WpdCameraAgentProtocolV2Tests.StateReaderRefusesAMalformedAliasListAsync),
    ("WPD dual v2 client writes and reads every sample, and the hello comes first (#351)", WpdCameraAgentClientV2Tests.ClientWritesAndReadsEverySampleAsync),
    ("WPD dual v2 client reads every refusal sample as a typed refusal (#351)", WpdCameraAgentClientV2Tests.ClientReadsEveryRefusalSampleAsTypedAsync),
    ("WPD dual v3 tables are the tables of the sample index (#351)", WpdCameraAgentProtocolV3Tests.TablesAreTheTablesOfTheIndexAsync),
    ("WPD pair capture uses the current Stage 3 permission and hold state (#351)", WpdStage3ReviewTests.CaptureUsesOnlyCurrentStage3StateAsync),
    ("WPD pair review verifies each image before display, acceptance and export (#351)", WpdStage3ReviewTests.WpdReviewVerifiesOpenAcceptAndExportAsync),
    ("WPD one original is handed on only after its length and SHA-256 match (#351)", WpdStage3ReviewTests.WpdOneOriginalIsHandedOnOnlyAfterVerificationAsync),
    ("WPD one original is found where the pair opens it, and the pair still opens (#351)", WpdStage3ReviewTests.WpdOneOriginalIsFoundWhereThePairOpensItAsync),
    ("WPD one original that does not check out is not handed on and leaves no file open (#351)", WpdStage3ReviewTests.WpdOneOriginalThatDoesNotCheckOutIsNotHandedOnAsync),
    ("WPD one original cannot change while its lease is held (#351)", WpdStage3ReviewTests.WpdOneOriginalCannotChangeWhileItsLeaseIsHeldAsync),
    ("WPD pair review files source only reads (#351)", WpdStage3ReviewTests.WpdPairReviewFilesSourceOnlyReadsAsync),
    ("WPD export directory pin refuses only removal and still allows the publishing rename (#351)", WpdStage3ReviewTests.ExportDirectoryPinRefusesOnlyRemovalAsync),
    ("A legacy review record without a version still reads (#351)", WpdStage3ReviewTests.LegacyReviewWithoutVersionStillReadsAsync),
    ("WPD review of a remade composite has its own record and leaves the earlier one as it was (#445)", WpdPairReviewRevisionTests.ARemadeCompositeHasItsOwnRecordAndTheEarlierOneStaysAsync),
    ("WPD review record whose names do not agree is refused, and the old form still reads (#445)", WpdPairReviewRevisionTests.ARecordWhoseNamesDoNotAgreeIsRefusedAsync),
    ("WPD review verify looks only at the folder of the version (#445)", WpdPairReviewRevisionTests.VerifyLooksOnlyAtTheFolderOfTheVersionAsync),
    ("WPD review opens a later version only from its folder and makes no record without it (#445)", WpdPairReviewRevisionTests.OpeningALaterVersionNeedsItsFolderAndMakesNoRecordWithoutItAsync),
    ("WPD review export writes the composite of the version that was accepted (#445)", WpdPairReviewRevisionTests.ExportWritesTheCompositeOfTheVersionThatWasAcceptedAsync),
    ("WPD export names are built from the rule, with the digits, the dates and the overflow right (#443)", WpdExportNamingTests.NamesAreBuiltFromTheRuleAsync),
    ("WPD export names do not depend on the current culture (#443)", WpdExportNamingTests.NamesDoNotDependOnTheCurrentCultureAsync),
    ("WPD export name problems are reported in order and no character is rewritten (#443)", WpdExportNamingTests.NameProblemsAreReportedAndNothingIsRewrittenAsync),
    ("WPD export next number moves only for a sequence and stops at the maximum (#443)", WpdExportNamingTests.TheNextNumberMovesOnlyForASequenceAsync),
    ("WPD export path length is checked against 259 characters (#443)", WpdExportNamingTests.PathLengthIsCheckedAgainstTheClassicLimitAsync),
    ("WPD export to a folder writes the recorded composite and never replaces a file (#443)", WpdExportNamingTests.ExportToFolderWritesTheRecordedCompositeAndNeverReplacesAsync),
    ("WPD export to a folder tells a missing, a not fixed local and an evidence folder apart (#443)", WpdExportNamingTests.ExportToFolderSeparatesFolderProblemsAsync),
    ("WPD export to a folder refuses the app's own records and settings folders (#456)", WpdExportNamingTests.ExportToFolderRefusesTheAppsOwnRecordsAndSettingsAsync),
    ("WPD export to a folder refuses names that are not plain names (#443)", WpdExportNamingTests.ExportToFolderRefusesNamesThatAreNotPlainNamesAsync),
    ("WPD export to a folder keeps the earlier rules for pending records and cancellation (#443)", WpdExportNamingTests.ExportToFolderKeepsTheEarlierRulesForRecordsAndCancellationAsync),
    ("WPD originals are output byte for byte, each under its own name (#458)", WpdOriginalsExportTests.BothOriginalsAreCopiedByteForByteAsync),
    ("WPD originals output never replaces a file, and one taken name stops the whole output (#458)", WpdOriginalsExportTests.ATakenNameStopsTheWholeOutputAndReplacesNothingAsync),
    ("WPD originals that do not check out are not output and a .partial is no source (#458)", WpdOriginalsExportTests.AnOriginalThatDoesNotCheckOutIsNotOutputAsync),
    ("WPD originals output keeps the first file when the second fails (#458)", WpdOriginalsExportTests.AFailureAfterTheFirstFileKeepsTheFirstFileAsync),
    ("WPD originals output refuses the app's own folders (#458)", WpdOriginalsExportTests.TheAppsOwnFoldersAreRefusedAsync),
    ("WPD originals output does not follow a linked camera folder (#458)", WpdOriginalsExportTests.ALinkedCameraFolderIsNotASourceAsync),
    ("WPD originals output refuses outputs that are not valid before anything is read (#458)", WpdOriginalsExportTests.OutputsThatAreNotValidAreRefusedBeforeAnythingIsReadAsync),
    ("WPD originals output failures name no path, run or digest (#458)", WpdOriginalsExportTests.NoFailureNamesAPathARunOrADigestAsync),
    ("WPD export preferences round trip and are replaced in one step (#443)", WpdExportNamingTests.PreferencesRoundTripAndAreReplacedInOneStepAsync),
    ("WPD export preferences that are not exactly right read as the default (#443)", WpdExportNamingTests.PreferencesThatAreNotExactlyRightReadAsTheDefaultAsync),
    ("WPD export preferences that cannot be written leave the old file (#443)", WpdExportNamingTests.PreferencesThatCannotBeWrittenLeaveTheOldFileAsync),
    ("WPD export preferences live beside the evidence and not inside it (#443)", WpdExportNamingTests.PreferencesKnownFolderIsBesideTheEvidenceAndNotInsideItAsync),
    ("WPD export destination takes a drive or a share, written exactly as Windows writes it (#458)", WpdExportNamingTests.DestinationFormsAreReadStrictlyAsync),
    ("WPD export destination knows this PC by its names and addresses (#458)", WpdExportNamingTests.DestinationKnowsThisComputerByItsNamesAsync),
    ("WPD export destination refuses the app's own folders by any other name (#458)", WpdExportNamingTests.DestinationRefusesTheAppsOwnFoldersByAnyOtherNameAsync),
    ("WPD export destination never publishes a file that does not read back (#458)", WpdExportNamingTests.DestinationNeverPublishesAFileThatDoesNotReadBackAsync),
    ("WPD export destination gives up a write that does not finish and leaves nothing (#458)", WpdExportNamingTests.DestinationGivesUpAWriteThatDoesNotFinishAsync),
    ("WPD export destination failures name no path (#458)", WpdExportNamingTests.DestinationFailuresNameNoPathAsync),
    ("WPD export destination warns about removable and network folders and still writes (#458)", WpdExportNamingTests.DestinationWarnsAboutRemovableAndNetworkFoldersAndStillWritesAsync),
    ("WPD export destination shared entry checks its arguments (#458)", WpdExportNamingTests.DestinationSharedEntryChecksItsArgumentsAsync),
    ("WPD export destination reads a full volume from the Windows code of a write failure (#469)", WpdExportNamingTests.DestinationFullIsReadFromTheWin32CodeOfAWriteFailureAsync),
    ("WPD export destination that is full during the write is its own kind and leaves nothing (#469)", WpdExportNamingTests.DestinationFullDuringTheWriteIsItsOwnKindAndLeavesNothingAsync),
    ("WPD export destination is not called full for another write failure (#469)", WpdExportNamingTests.DestinationFullIsNotSaidForAnotherWriteFailureAsync),
    ("WPD export destination is full for the Windows codes of the staging file and the naming (#469)", WpdExportNamingTests.DestinationFullIsSaidForTheWindowsCodesOfStagingAndNamingAsync),
    ("WPD review record left half-written stops no save, read or acceptance of the pair store (#469)", WpdPairReviewRevisionTests.ALeftoverTemporaryRecordStopsNothingInThePairStoreAsync),
    ("A review record left half-written still refuses in the stores that are not the pair store (#469)", WpdPairReviewRevisionTests.ALeftoverTemporaryRecordStillRefusesInTheOtherStoresAsync),
    ("WPD display preferences have the fixed defaults and bring every number into range (#459)", WpdDisplayPreferencesStoreTests.DefaultsAndClampingAreFixedAsync),
    ("WPD display preferences round trip and are replaced in one step (#459)", WpdDisplayPreferencesStoreTests.PreferencesRoundTripAndAreReplacedInOneStepAsync),
    ("WPD display preferences that are not exactly right read as the default (#459)", WpdDisplayPreferencesStoreTests.PreferencesThatAreNotExactlyRightReadAsTheDefaultAsync),
    ("WPD display preferences that cannot be written are reported and nothing throws (#459)", WpdDisplayPreferencesStoreTests.PreferencesThatCannotBeWrittenAreReportedAndNothingThrowsAsync),
    ("WPD display preferences live in the settings folder of the export preferences (#459)", WpdDisplayPreferencesStoreTests.PreferencesKnownFolderIsTheSettingsFolderOfTheExportPreferencesAsync),
    ("WPD dual v3 codec reads and writes every accepted sample and the client writes the requests byte for byte (#351)", WpdCameraAgentProtocolV3Tests.AcceptedSamplesAsync),
    ("WPD dual v3 codec reads every refusal sample as a typed refusal and refuses to write what the samples refuse (#351)", WpdCameraAgentProtocolV3Tests.RefusalSamplesAsync),
    ("WPD dual v3 codec reads an envelope of another version and a hello of another stage as a version mismatch (#351)", WpdCameraAgentProtocolV3Tests.AVersionThatDoesNotMatchIsReadAsOneAsync),
    ("WPD dual v3 codec refuses an answer that breaks one of the checks 1 to 14, one check at a time (#351)", WpdCameraAgentProtocolV3Tests.ClientVerificationBreaksOneCheckAtATimeAsync),
    ("WPD dual v3 codec does not refuse a state that is right (#351)", WpdCameraAgentProtocolV3Tests.CorrectStatesAreNotRefusedAsync),
    ("WPD dual v3 codec reads every warning code of the registration record and keeps the rules of the gate (#351)", WpdCameraAgentProtocolV3Tests.EveryWarningCodeOfTheRecordIsReadAsync),
    ("WPD dual v3 text rules are the earlier rules on every sentence and keep the run ID and the digest out of them (#351)", WpdCameraAgentProtocolV3Tests.TextRulesAreTheEarlierRulesOnEverySentenceAsync),
    ("WPD dual v3 refusal sentences are the Agent's own from hello and the source holds none (#351)", WpdCameraAgentProtocolV3Tests.RefusalSentencesComeFromHelloAndNotFromTheSourceAsync),
    ("WPD dual v3 types hold the answer and make no comparison (#351)", WpdCameraAgentProtocolV3Tests.TypesHoldTheAnswerAndMakeNoComparisonAsync),
    ("WPD dual v1, v2 and v3 codecs refuse each other's answers (#351)", WpdCameraAgentProtocolV3Tests.CodecsOfTheThreeVersionsRefuseEachOthersAnswersAsync),
    ("WPD dual v3 codec writes the requests of the press table field for field (#351)", WpdCameraAgentProtocolV3Tests.PressRequestsAreWrittenFieldForFieldAsync),
    ("WPD dual v3 codec treats broken envelopes, fields and pictures as violations (#351)", WpdCameraAgentProtocolV3Tests.BrokenAnswersAreViolationsAsync),
    ("WPD dual v3 client writes and reads every sample, and the hello comes first (#351)", WpdCameraAgentClientV3Tests.ClientWritesAndReadsEverySampleAsync),
    ("WPD dual v3 client reads every refusal sample as a typed refusal with the sentence of hello's table (#351)", WpdCameraAgentClientV3Tests.ClientReadsEveryRefusalSampleAsTypedAsync),
    ("WPD dual v3 client writes nothing before an accepted hello (#351)", WpdCameraAgentClientV3Tests.NothingIsWrittenBeforeAnAcceptedHelloAsync),
    ("WPD dual v3 client stops at an Agent of another version and does not call it untrusted (#351)", WpdCameraAgentClientV3Tests.AnAgentOfAnotherVersionStopsTheClientAndIsNotDistrustedAsync),
    ("WPD dual v3 client distrusts an Agent that breaks the agreement after the hello and still sends a stop (#351)", WpdCameraAgentClientV3Tests.AnAnswerThatBreaksTheAgreementAfterTheHelloDistrustsTheAgentAsync),
    ("WPD dual v3 client distrusts an Agent whose hello changes (#351)", WpdCameraAgentClientV3Tests.AHelloThatChangesDistrustsTheAgentAsync),
    ("WPD dual v3 client sends nothing again and makes no press ID for a retry (#351)", WpdCameraAgentClientV3Tests.NothingIsSentAgainAndNoPressIdIsMadeForARetryAsync),
    ("WPD dual v3 press that is not sent does not use a press ID (#351)", WpdCameraAgentClientV3Tests.APressThatIsNotSentDoesNotUseAPressIdAsync),
    ("WPD dual v3 refused press is given the sentence of hello for its code (#351)", WpdCameraAgentClientV3Tests.ARefusedPressIsGivenTheSentenceOfHelloForItsCodeAsync),
    ("WPD dual v3 stage 3 presses wait five seconds and the other presses wait as before (#351)", WpdCameraAgentClientV3Tests.Stage3PressesWaitFiveSecondsAndTheOthersWaitAsBeforeAsync),
    ("WPD dual v3 client source holds no sentence of the refusal table (#351)", WpdCameraAgentClientV3Tests.TheClientSourceHoldsNoSentenceOfTheTableAsync),
    ("WPD dual v3 camera settings samples are read and their requests written byte for byte (#416)", WpdCameraAgentProtocolV3Tests.CameraSettingsSamplesAreReadAndWrittenAsync),
    ("WPD dual v3 camera settings press carries no value and only the fields of its action (#416)", WpdCameraAgentProtocolV3Tests.CameraSettingsPressCarriesNoValueAsync),
    ("WPD dual v3 camera settings state broken in one place is a violation (#416)", WpdCameraAgentProtocolV3Tests.BrokenCameraSettingsStatesAreViolationsAsync),
    ("WPD dual v3 client reads the settings screen, or the refusal of an Agent without it, and presses it (#416)", WpdCameraAgentClientV3Tests.CameraSettingsAreReadAndPressedAsync),
    ("WPD dual v3 seam view samples are read and their requests written byte for byte (#351, #418)", WpdCameraAgentProtocolV3Tests.SeamViewSamplesAreReadAndWrittenAsync),
    ("WPD dual v3 seam view answer broken in one place is a violation (#351, #418)", WpdCameraAgentProtocolV3Tests.BrokenSeamViewAnswersAreViolationsAsync),
    ("WPD dual v3 seam view point is read in the forms the Agent writes (#351, #418)", WpdCameraAgentProtocolV3Tests.SeamViewPointIsReadInTheFormsTheAgentWritesAsync),
    ("WPD dual v3 client reads the seam view, or the refusal of an Agent without it (#351, #418)", WpdCameraAgentClientV3Tests.SeamViewIsReadOrRefusedAsUnsupportedAsync),
    ("WPD dual v3 recalibration names and tables are the names of the agreement (#351, #439)", WpdCameraAgentProtocolV3Tests.RecalibrationNamesAndTablesAreTheNamesOfTheAgreementAsync),
    ("WPD dual v3 calibration request has an empty payload (#351, #439)", WpdCameraAgentProtocolV3Tests.CalibrationRequestHasAnEmptyPayloadAsync),
    ("WPD dual v3 recalibration press requests are written field for field (#351, #439)", WpdCameraAgentProtocolV3Tests.RecalibrationPressRequestsAreWrittenFieldForFieldAsync),
    ("WPD dual v3 recalibration press of a choice names the serials of its answer (#351, #439)", WpdCameraAgentProtocolV3Tests.RecalibrationPressOfAChoiceNamesTheSerialsOfItsAnswerAsync),
    ("WPD dual v3 recalibration answers are read against the press that was sent (#351, #439)", WpdCameraAgentProtocolV3Tests.RecalibrationAnswersAreReadAgainstThePressThatWasSentAsync),
    ("WPD dual v3 recalibration refusals are read with the codes of the pair capture (#351, #439)", WpdCameraAgentProtocolV3Tests.RecalibrationRefusalsAreReadWithTheCodesOfTheCapturePairAsync),
    ("WPD dual v3 calibration answers of every phase are read (#351, #439)", WpdCameraAgentProtocolV3Tests.CalibrationAnswersOfEveryPhaseAreReadAsync),
    ("WPD dual v3 calibration answer fields are carried as the Agent said them (#351, #439)", WpdCameraAgentProtocolV3Tests.CalibrationAnswerFieldsAreCarriedAsTheAgentSaidThemAsync),
    ("WPD dual v3 calibration controls are open only for a stage 3 Agent and a choice that the Agent offers and enables (#351, #439)", WpdCameraAgentProtocolV3Tests.CalibrationControlsAreOpenOnlyForAStageThreeAgentAndAnOfferedChoiceAsync),
    ("WPD dual v3 Agent without the recalibration refuses the read as unknown (#351, #439)", WpdCameraAgentProtocolV3Tests.AnAgentWithoutTheRecalibrationRefusesTheReadAsUnknownAsync),
    ("WPD dual v3 calibration answer broken in one place is a violation (#351, #439)", WpdCameraAgentProtocolV3Tests.BrokenCalibrationAnswersAreViolationsAsync),
    ("WPD dual v3 recalibration sources hold no sentence (#351, #439)", WpdCameraAgentProtocolV3Tests.TheRecalibrationSourcesHoldNoSentenceAsync),
    ("WPD dual v3 calibration samples are read and their press requests written byte for byte (#351, #439)", WpdCameraAgentProtocolV3Tests.CalibrationSamplesAreReadAndWrittenAsync),
    ("WPD dual v3 client reads the calibration, or the refusal of an Agent without it (#351, #439)", WpdCameraAgentClientV3Tests.CalibrationIsReadOrRefusedAsUnsupportedAsync),
    ("WPD dual v3 AF area names and tables are the names of the agreement (#351, #426)", WpdCameraAgentProtocolV3Tests.AfAreaNamesAndTablesAreTheNamesOfTheAgreementAsync),
    ("WPD dual v3 afArea request has an empty payload (#351, #426)", WpdCameraAgentProtocolV3Tests.AfAreaRequestHasAnEmptyPayloadAsync),
    ("WPD dual v3 MoveAfArea press requests are written field for field (#351, #426)", WpdCameraAgentProtocolV3Tests.MoveAfAreaPressRequestsAreWrittenFieldForFieldAsync),
    ("WPD dual v3 MoveAfArea answers are read against the press that was sent (#351, #426)", WpdCameraAgentProtocolV3Tests.MoveAfAreaAnswersAreReadAgainstThePressThatWasSentAsync),
    ("WPD dual v3 afArea answer is read as the Agent said it (#351, #426)", WpdCameraAgentProtocolV3Tests.AfAreaAnswerIsReadAsTheAgentSaidItAsync),
    ("WPD dual v3 afArea answer broken in one place is a violation (#351, #426)", WpdCameraAgentProtocolV3Tests.BrokenAfAreaAnswersAreViolationsAsync),
    ("WPD dual v3 afArea samples are read and their press requests written byte for byte (#351, #426)", WpdCameraAgentProtocolV3Tests.AfAreaSamplesAreReadAndWrittenAsync),
    ("WPD dual v3 AF area sources hold no sentence of the refusal table (#351, #426)", WpdCameraAgentProtocolV3Tests.TheAfAreaSourcesHoldNoSentenceAsync),
    ("WPD dual v3 client reads the AF area, or the refusal of an Agent without it (#351, #426)", WpdCameraAgentClientV3Tests.AfAreaIsReadOrRefusedAsUnsupportedAsync),
    ("WPD dual v3 client moves the AF area by a press that names the clicked frame (#351, #426)", WpdCameraAgentClientV3Tests.AfAreaIsMovedByAPressThatNamesTheClickedFrameAsync),
    ("WPD dual v3 joined AF area names and tables are the names of the agreement (#442)", WpdCameraAgentProtocolV3Tests.AfAreaJoinedNamesAndTablesAreTheNamesOfTheAgreementAsync),
    ("WPD dual v3 afAreaJoined request has an empty payload (#442)", WpdCameraAgentProtocolV3Tests.AfAreaJoinedRequestHasAnEmptyPayloadAsync),
    ("WPD dual v3 MoveAfAreaJoined press requests are written field for field (#442)", WpdCameraAgentProtocolV3Tests.MoveAfAreaJoinedPressRequestsAreWrittenFieldForFieldAsync),
    ("WPD dual v3 joined AF area press answers are read against the press that was sent (#442)", WpdCameraAgentProtocolV3Tests.AfAreaJoinedAnswersAreReadAgainstThePressThatWasSentAsync),
    ("WPD dual v3 afAreaJoined answer is read as the Agent said it (#442)", WpdCameraAgentProtocolV3Tests.AfAreaJoinedAnswerIsReadAsTheAgentSaidItAsync),
    ("WPD dual v3 afAreaJoined answer broken in one place is a violation (#442)", WpdCameraAgentProtocolV3Tests.BrokenAfAreaJoinedAnswersAreViolationsAsync),
    ("WPD dual v3 afAreaJoined samples are read and their press requests written byte for byte (#442)", WpdCameraAgentProtocolV3Tests.AfAreaJoinedSamplesAreReadAndWrittenAsync),
    ("WPD dual v3 joined AF area sources hold no sentence of the refusal table (#442)", WpdCameraAgentProtocolV3Tests.TheAfAreaJoinedSourcesHoldNoSentenceAsync),
    ("WPD dual v3 client reads the joined AF area, or the refusal of an Agent without it (#442)", WpdCameraAgentClientV3Tests.AfAreaJoinedIsReadOrRefusedAsUnsupportedAsync),
    ("WPD dual v3 client moves and focuses the joined AF area by presses (#442)", WpdCameraAgentClientV3Tests.AfAreaJoinedIsMovedAndFocusedByPressesAsync),
    ("WPD dual v3 focus marks names are the names of the agreement (#442)", WpdCameraAgentProtocolV3Tests.AfAreaMarksNamesAreTheNamesOfTheAgreementAsync),
    ("WPD dual v3 afAreaMarks request has an empty payload (#442)", WpdCameraAgentProtocolV3Tests.AfAreaMarksRequestHasAnEmptyPayloadAsync),
    ("WPD dual v3 afAreaMarks answer is read as the Agent said it (#442)", WpdCameraAgentProtocolV3Tests.AfAreaMarksAnswerIsReadAsTheAgentSaidItAsync),
    ("WPD dual v3 afAreaMarks answer broken in one place is a violation (#442)", WpdCameraAgentProtocolV3Tests.BrokenAfAreaMarksAnswersAreViolationsAsync),
    ("WPD dual v3 afAreaMarks samples are read as the fixtures say (#442)", WpdCameraAgentProtocolV3Tests.AfAreaMarksSamplesAreReadAsTheFixturesSayAsync),
    ("WPD dual v3 focus marks sources hold no sentence of the refusal table (#442)", WpdCameraAgentProtocolV3Tests.TheAfAreaMarksSourcesHoldNoSentenceAsync),
    ("WPD dual v3 client reads the focus marks, or the refusal of an Agent without them (#442)", WpdCameraAgentClientV3Tests.AfAreaMarksAreReadOrRefusedAsUnsupportedAsync),
    ("WPD dual v3 compositeOverlap names are the names of the agreement (#454)", WpdCameraAgentProtocolV3Tests.CompositeOverlapNamesAreTheNamesOfTheAgreementAsync),
    ("WPD dual v3 compositeOverlap request has an empty payload (#454)", WpdCameraAgentProtocolV3Tests.CompositeOverlapRequestHasAnEmptyPayloadAsync),
    ("WPD dual v3 compositeOverlap answer is read as the Agent said it (#454)", WpdCameraAgentProtocolV3Tests.CompositeOverlapAnswerIsReadAsTheAgentSaidItAsync),
    ("WPD dual v3 compositeOverlap refusals are the ones of the operation (#454)", WpdCameraAgentProtocolV3Tests.CompositeOverlapRefusalsAreTheOnesOfTheOperationAsync),
    ("WPD dual v3 compositeOverlap answer broken in one place is a violation (#454)", WpdCameraAgentProtocolV3Tests.BrokenCompositeOverlapAnswersAreViolationsAsync),
    ("WPD dual v3 compositeOverlap rows at the limits are accepted (#454)", WpdCameraAgentProtocolV3Tests.CompositeOverlapRowsAtTheLimitsAreAcceptedAsync),
    ("WPD dual v3 compositeOverlap samples are read as the fixtures say (#454)", WpdCameraAgentProtocolV3Tests.CompositeOverlapSamplesAreReadAsTheFixturesSayAsync),
    ("WPD dual v3 compositeOverlap reader cases are violations that hold no value (#454)", WpdCameraAgentProtocolV3Tests.CompositeOverlapReaderCasesAreViolationsWithoutValuesAsync),
    ("WPD dual v3 compositeOverlap sources hold no sentence of the refusal table (#454)", WpdCameraAgentProtocolV3Tests.TheCompositeOverlapSourcesHoldNoSentenceAsync),
    ("WPD dual v3 client reads the compositeOverlap, or the refusal of an Agent without it (#454)", WpdCameraAgentClientV3Tests.CompositeOverlapIsReadOrRefusedAsUnsupportedAsync),
    ("WPD dual v3 resultOriginals names are the names of the agreement (#458)", WpdCameraAgentProtocolV3Tests.ResultOriginalsNamesAreTheNamesOfTheAgreementAsync),
    ("WPD dual v3 resultOriginals request has an empty payload (#458)", WpdCameraAgentProtocolV3Tests.ResultOriginalsRequestHasAnEmptyPayloadAsync),
    ("WPD dual v3 resultOriginals answer is read as the Agent said it (#458)", WpdCameraAgentProtocolV3Tests.ResultOriginalsAnswerIsReadAsTheAgentSaidItAsync),
    ("WPD dual v3 resultOriginals refusals are the ones of the operation (#458)", WpdCameraAgentProtocolV3Tests.ResultOriginalsRefusalsAreTheOnesOfTheOperationAsync),
    ("WPD dual v3 resultOriginals answer broken in one place is a violation (#458)", WpdCameraAgentProtocolV3Tests.BrokenResultOriginalsAnswersAreViolationsAsync),
    ("WPD dual v3 resultOriginals samples are read as the fixtures say (#458)", WpdCameraAgentProtocolV3Tests.ResultOriginalsSamplesAreReadAsTheFixturesSayAsync),
    ("WPD dual v3 resultOriginals reader cases are violations that hold no value (#458)", WpdCameraAgentProtocolV3Tests.ResultOriginalsReaderCasesAreViolationsWithoutValuesAsync),
    ("WPD dual v3 resultOriginals sources hold no sentence of the refusal table (#458)", WpdCameraAgentProtocolV3Tests.TheResultOriginalsSourcesHoldNoSentenceAsync),
    ("WPD dual v3 client reads the resultOriginals, or the refusal of an Agent without it (#458)", WpdCameraAgentClientV3Tests.ResultOriginalsIsReadOrRefusedAsUnsupportedAsync),
    ("WPD dual v3 result hand adjustment names and tables are the names of the agreement (#445)", WpdCameraAgentProtocolV3Tests.ResultAdjustNamesAndTablesAreTheNamesOfTheAgreementAsync),
    ("WPD dual v3 resultAdjust request has an empty payload (#445)", WpdCameraAgentProtocolV3Tests.ResultAdjustRequestHasAnEmptyPayloadAsync),
    ("WPD dual v3 AdjustResult press requests are written field for field (#445)", WpdCameraAgentProtocolV3Tests.AdjustResultPressRequestsAreWrittenFieldForFieldAsync),
    ("WPD dual v3 AdjustResult press answers are read against the press that was sent (#445)", WpdCameraAgentProtocolV3Tests.AdjustResultAnswersAreReadAgainstThePressThatWasSentAsync),
    ("WPD dual v3 resultAdjust answer is read as the Agent said it (#445)", WpdCameraAgentProtocolV3Tests.ResultAdjustAnswerIsReadAsTheAgentSaidItAsync),
    ("WPD dual v3 resultAdjust answer broken in one place is a violation (#445)", WpdCameraAgentProtocolV3Tests.BrokenResultAdjustAnswersAreViolationsAsync),
    ("WPD dual v3 result version is read only for a composite made again (#445)", WpdCameraAgentProtocolV3Tests.ResultRevisionIsReadOnlyForAMadeAgainCompositeAsync),
    ("WPD dual v3 resultAdjust samples are read and their press requests written byte for byte (#445)", WpdCameraAgentProtocolV3Tests.ResultAdjustSamplesAreReadAndWrittenAsync),
    ("WPD dual v3 result hand adjustment sources hold no sentence of the refusal table (#445)", WpdCameraAgentProtocolV3Tests.TheResultAdjustSourcesHoldNoSentenceAsync),
    ("WPD dual v3 client reads the result hand adjustment, or the refusal of an Agent without it (#445)", WpdCameraAgentClientV3Tests.ResultAdjustIsReadOrRefusedAsUnsupportedAsync),
    ("WPD dual v3 client presses the result hand adjustment as a step, a reset, a remake or a keep (#445, #471)", WpdCameraAgentClientV3Tests.ResultAdjustIsPressedAsAStepAResetOrARemakeAsync),
    ("WPD dual v3 result preview names and tables are the names of the agreement (#446)", WpdCameraAgentProtocolV3Tests.ResultPreviewNamesAndTablesAreTheNamesOfTheAgreementAsync),
    ("WPD dual v3 resultPreview request is written field for field (#446)", WpdCameraAgentProtocolV3Tests.ResultPreviewRequestsAreWrittenFieldForFieldAsync),
    ("WPD dual v3 resultPreview answer is read as the Agent said it (#446)", WpdCameraAgentProtocolV3Tests.ResultPreviewAnswerIsReadAsTheAgentSaidItAsync),
    ("WPD dual v3 resultPreview answer broken in one place is a violation (#446)", WpdCameraAgentProtocolV3Tests.BrokenResultPreviewAnswersAreViolationsAsync),
    ("WPD dual v3 resultPreview crop is the crop that was asked for (#446)", WpdCameraAgentProtocolV3Tests.ResultPreviewCropIsTheCropThatWasAskedForAsync),
    ("WPD dual v3 resultPreview samples are read and their requests written byte for byte (#446)", WpdCameraAgentProtocolV3Tests.ResultPreviewSamplesAreReadAndWrittenAsync),
    ("WPD dual v3 result preview sources hold no sentence of the refusal table (#446)", WpdCameraAgentProtocolV3Tests.TheResultPreviewSourcesHoldNoSentenceAsync),
    ("WPD dual v3 client reads the result preview, or the refusal of an Agent without it (#446)", WpdCameraAgentClientV3Tests.ResultPreviewIsReadOrRefusedAsUnsupportedAsync),
    ("WPD dual v3 result put-away names and tables are the names of the agreement (#449)", WpdCameraAgentProtocolV3Tests.ResultDismissNamesAndTablesAreTheNamesOfTheAgreementAsync),
    ("WPD dual v3 DismissResult press request is written field for field (#449)", WpdCameraAgentProtocolV3Tests.DismissResultPressRequestIsWrittenFieldForFieldAsync),
    ("WPD dual v3 DismissResult press answers are read against the press that was sent (#449)", WpdCameraAgentProtocolV3Tests.DismissResultAnswersAreReadAgainstThePressThatWasSentAsync),
    ("WPD dual v3 put-away sources hold no sentence of the refusal table (#449)", WpdCameraAgentProtocolV3Tests.TheResultDismissSourcesHoldNoSentenceAsync),
    ("WPD dual v3 DismissResult samples are read and their press requests written byte for byte (#449)", WpdCameraAgentProtocolV3Tests.ResultDismissSamplesAreReadAndWrittenAsync),
    ("WPD dual v3 samples of the live rows are read and carry their row where the index says (#453, #304)", WpdCameraAgentProtocolV3Tests.LiveRowSamplesAreReadAsync),
    ("WPD dual v3 states of the Live View with one body of the two are read with their sentences (#460)", WpdCameraAgentProtocolV3Tests.OneBodyLiveStatesAreReadAsync),
    ("WPD dual v3 states of the Live View with one body of the two keep the checks of the reader (#460)", WpdCameraAgentProtocolV3Tests.OneBodyLiveStatesKeepTheReadersChecksAsync),
    ("WPD dual v3 capture of one camera lists the body that is there and refuses the one that was not found (#460)", WpdCameraAgentProtocolV3Tests.OneBodyLiveCaptureOneIsReadAsync),
    ("WPD dual v3 client presses the put-away once with a press ID of its own (#449)", WpdCameraAgentClientV3Tests.ResultDismissIsPressedOnceWithAPressIdOfItsOwnAsync),
    ("WPD dual v3 readSendsEnded names are the names of the agreement (#451)", WpdCameraAgentProtocolV3Tests.SendsEndedNamesAreTheNamesOfTheAgreementAsync),
    ("WPD dual v3 readSendsEnded request has an empty payload (#451)", WpdCameraAgentProtocolV3Tests.SendsEndedRequestHasAnEmptyPayloadAsync),
    ("WPD dual v3 readSendsEnded answer is read as the Agent said it (#451)", WpdCameraAgentProtocolV3Tests.SendsEndedAnswerIsReadAsTheAgentSaidItAsync),
    ("WPD dual v3 readSendsEnded answer broken in one place is a violation (#451)", WpdCameraAgentProtocolV3Tests.BrokenSendsEndedAnswersAreViolationsAsync),
    ("WPD dual v3 readSendsEnded samples are read as the fixtures say (#451)", WpdCameraAgentProtocolV3Tests.SendsEndedSamplesAreReadAsTheFixturesSayAsync),
    ("WPD dual v3 readSendsEnded source holds no sentence of the refusal table (#451)", WpdCameraAgentProtocolV3Tests.TheSendsEndedSourceHoldsNoSentenceAsync),
    ("WPD dual v3 client reads whether the Agent sends nothing more, or the refusal of an Agent without it (#451)", WpdCameraAgentClientV3Tests.SendsEndedIsReadOrRefusedAsUnsupportedAsync),
    ("WPD dual v3 rigLayout names are the names of the agreement (#463)", WpdCameraAgentProtocolV3Tests.RigLayoutNamesAreTheNamesOfTheAgreementAsync),
    ("WPD dual v3 rigLayout request has an empty payload (#463)", WpdCameraAgentProtocolV3Tests.RigLayoutRequestHasAnEmptyPayloadAsync),
    ("WPD dual v3 rigLayout answer is read as the Agent said it (#463)", WpdCameraAgentProtocolV3Tests.RigLayoutAnswerIsReadAsTheAgentSaidItAsync),
    ("WPD dual v3 rigLayout answer broken in one place is a violation (#463)", WpdCameraAgentProtocolV3Tests.BrokenRigLayoutAnswersAreViolationsAsync),
    ("WPD dual v3 rigLayout display read sets aside the content of a broken answer (#465)", WpdCameraAgentProtocolV3Tests.RigLayoutDisplayReadSetsAsideTheContentOfABrokenAnswerAsync),
    ("WPD dual v3 rigLayout refusals are the ones of the operation (#463)", WpdCameraAgentProtocolV3Tests.RigLayoutRefusalsAreTheOnesOfTheOperationAsync),
    ("WPD dual v3 placement press requests are written field for field (#463)", WpdCameraAgentProtocolV3Tests.RigLayoutPressRequestsAreWrittenFieldForFieldAsync),
    ("WPD dual v3 placement press answers are read against the press that was sent (#463)", WpdCameraAgentProtocolV3Tests.RigLayoutPressAnswersAreReadAgainstThePressThatWasSentAsync),
    ("WPD dual v3 placement press refusals are the ones of the press (#463)", WpdCameraAgentProtocolV3Tests.RigLayoutPressRefusalsAreTheOnesOfThePressAsync),
    ("WPD dual v3 rigLayout samples are read as the fixtures say (#463)", WpdCameraAgentProtocolV3Tests.RigLayoutSamplesAreReadAsTheFixturesSayAsync),
    ("WPD dual v3 client reads the placement, or the refusal of an Agent without it (#463)", WpdCameraAgentClientV3Tests.RigLayoutIsReadOrRefusedAsUnsupportedAsync),
    ("WPD dual v3 client does not distrust the Agent for a placement answer whose content is broken (#465)", WpdCameraAgentClientV3Tests.RigLayoutAnswerThatBreaksTheContentIsNotUsedAndDoesNotDistrustAsync),
    ("WPD dual v3 client still distrusts the Agent for a placement answer whose envelope is broken (#465)", WpdCameraAgentClientV3Tests.RigLayoutAnswerThatBreaksTheEnvelopeStillDistrustsAsync),
    ("WPD dual v3 client sends each placement press once and the turns are refused as unknown (#463)", WpdCameraAgentClientV3Tests.RigLayoutPressesAreSentOnceAndTheTurnsAreRefusedAsUnknownAsync),
    ("WPD dual v3 client does not send a placement press again after a transport failure (#463)", WpdCameraAgentClientV3Tests.RigLayoutPressIsNotSentAgainAfterATransportFailureAsync),
    ("WPD dual v3 client waits for the swap and the turns as long as for a Live View start (#464)", WpdCameraAgentClientV3Tests.RigLayoutPressesWaitAsLongAsALiveStartAsync),
    ("WPD dual v3 one-camera capture names and tables are the names of the agreement (#351)", WpdCameraAgentProtocolV3Tests.OneCameraNamesAndTablesAreTheNamesOfTheAgreementAsync),
    ("WPD dual v3 oneCameraCapture request has an empty payload (#351)", WpdCameraAgentProtocolV3Tests.OneCameraRequestHasAnEmptyPayloadAsync),
    ("WPD dual v3 CaptureOne press requests are written field for field (#351)", WpdCameraAgentProtocolV3Tests.CaptureOnePressRequestsAreWrittenFieldForFieldAsync),
    ("WPD dual v3 CaptureOne answers are read against the press that was sent (#351)", WpdCameraAgentProtocolV3Tests.CaptureOneAnswersAreReadAgainstThePressThatWasSentAsync),
    ("WPD dual v3 oneCameraCapture answer is read as the Agent said it (#351)", WpdCameraAgentProtocolV3Tests.OneCameraAnswerIsReadAsTheAgentSaidItAsync),
    ("WPD dual v3 oneCameraCapture answer broken in one place is a violation (#351)", WpdCameraAgentProtocolV3Tests.BrokenOneCameraAnswersAreViolationsAsync),
    ("WPD dual v3 oneCameraCapture button names are counted at every position (#351)", WpdCameraAgentProtocolV3Tests.OneCameraButtonNamesAreCountedAtEveryPositionAsync),
    ("WPD dual v3 results of one camera are read as the Agent said them (#351)", WpdCameraAgentProtocolV3Tests.OneCameraResultsAreReadAsTheAgentSaidThemAsync),
    ("WPD dual v3 results of one camera broken in one place are violations (#351)", WpdCameraAgentProtocolV3Tests.BrokenOneCameraResultsAreViolationsAsync),
    ("WPD dual v3 results without the oneCamera field are as they were (#351)", WpdCameraAgentProtocolV3Tests.ResultsWithoutTheOneCameraFieldAreAsTheyWereAsync),
    ("WPD dual v3 oneCamera samples are read and their press requests written byte for byte (#351)", WpdCameraAgentProtocolV3Tests.OneCameraSamplesAreReadAndWrittenAsync),
    ("WPD dual v3 one-camera capture sources hold no sentence of the refusal table (#351)", WpdCameraAgentProtocolV3Tests.TheOneCameraSourcesHoldNoSentenceAsync),
    ("WPD dual v3 client reads the one-camera capture, or the refusal of an Agent without it (#351)", WpdCameraAgentClientV3Tests.OneCameraCaptureIsReadOrRefusedAsUnsupportedAsync),
    ("WPD dual v3 client captures one camera by a press that names the camera and the serial (#351)", WpdCameraAgentClientV3Tests.OneCameraIsCapturedByAPressThatNamesTheCameraAndTheSerialAsync),
    ("WPD dual v3 client presses the recalibration with the serials of the answer (#351, #439)", WpdCameraAgentClientV3Tests.RecalibrationIsPressedWithTheSerialsOfTheAnswerAsync),
    ("WPD calibration pictures are read after the length and SHA-256 of the outcome match, and nothing is written (#351, #434)", WpdCalibrationImageFilesTests.APictureThatCheckedOutIsReadAndNothingIsWrittenAsync),
    ("WPD calibration pictures that do not check out are not handed on (#351, #434)", WpdCalibrationImageFilesTests.APictureThatDoesNotCheckOutIsNotHandedOnAsync),
    ("WPD calibration pictures are under the application folder on a fixed drive (#351, #434)", WpdCalibrationImageFilesTests.TheLocationIsUnderTheApplicationFolderAndOnAFixedDriveAsync),
    ("WPD calibration picture source only reads (#351, #434)", WpdCalibrationImageFilesTests.TheSourceOnlyReadsAsync),
    ("WPD dual v2 client writes nothing before an accepted hello (#351)", WpdCameraAgentClientV2Tests.NothingIsWrittenBeforeAnAcceptedHelloAsync),
    ("WPD dual v2 client stops at an Agent of stage 1 and never falls back to v1 (#351)", WpdCameraAgentClientV2Tests.AnAgentOfStageOneStopsTheClientAndNothingFallsBackToV1Async),
    ("WPD dual v2 client sends nothing again and makes no press ID for a retry (#351)", WpdCameraAgentClientV2Tests.NothingIsSentAgainAndNoPressIdIsMadeForARetryAsync),
    ("WPD dual v2 client sends only hello, state and stop to a distrusted Agent (#351)", WpdCameraAgentClientV2Tests.ADistrustedAgentGetsOnlyHelloStateAndStopAsync),
    ("WPD dual v2 handshake tells a version mismatch from the other endings (#351)", WpdCameraAgentClientV2Tests.HandshakeTellsAMismatchFromOtherEndingsAsync),
    ("WPD dual v2 stop waits for the live view to end and never sends an unanswered stop again (#351)", WpdCameraAgentClientV2Tests.StopWaitsForTheLiveViewToEndAndNeverSendsAnUnansweredStopAgainAsync),
    ("WPD dual v2 client talks over a real named pipe and an answer over the limit is cut off (#351)", WpdCameraAgentClientV2Tests.ClientTalksOverARealNamedPipeAndAnAnswerLongerThanTheLimitIsCutOffAsync),
    ("WPD dual v2 stop is sent again only after an accepted stop and at most three times (#351)", WpdCameraAgentClientV2Tests.AStopIsSentAgainOnlyAfterAnAcceptedStopAndAtMostThreeTimesAsync),
    ("WPD dual v1 and v2 clients hold the same timeouts (#351)", WpdCameraAgentClientV2Tests.V1AndV2ClientsHoldTheSameTimeoutsAsync),
    ("WPD dual v2 hand step that is not sent does not use a press ID (#351)", WpdCameraAgentClientV2Tests.AStepThatIsNotSentDoesNotUseAPressIdAsync),
    ("WPD dual v2 lifetime source sends no start and no hand step (#351)", WpdCameraAgentProtocolV2Tests.LifetimeSourceSendsNoStartAndNoHandStepAsync),
    ("WPD dual v2 answer is not read against an empty or malformed expectation (#351)", WpdCameraAgentProtocolV2Tests.AnAnswerIsNotReadAgainstAnEmptyExpectationAsync),
    ("WPD dual v2 codec, client and lifetime are named only by the files that hold them, and the window makes the stage and its Agent life in one place (#351)", WpdCameraAgentProtocolV2Tests.V2CodecIsNotReferencedByTheAppAsync),
    ("WPD dual v2 hello and stop wait are sent from one place each (#351)", WpdCameraAgentProtocolV2Tests.V2HelloAndStopWaitHaveOneCallerEachAsync),
    ("joined video status keeps the Agent's words byte for byte and never drops the not-verified row (#351)", LiveCompositeStatusTests.AgentWordsReachTheScreenUnchangedAsync),
    ("joined video status refuses an answer that would hide the not-verified row and owns its lists (#351)", LiveCompositeStatusTests.StatusRefusesWhatWouldHideTheUnverifiedRowAsync),
    ("joined video display types cannot be made around their own checks (#351)", LiveCompositeStatusTests.TypesCannotBeMadeAroundTheirChecksAsync),
    ("hand steps are pressable only when the Agent's stage, the Agent and the screen all allow them (#351)", LiveCompositeStatusTests.StepPositionNeedsEveryPermissionAsync),
    ("the words for an Agent that gave no reason are defined once and the screen does not judge an old picture (#351)", LiveCompositeStatusTests.TheWordsForAnAgentThatGaveNoReasonAreDefinedOnceAsync),
    ("hand step requests follow the Agent's table and carry the serial of the picture on screen (#351)", LiveCompositeStatusTests.HandStepRequestsFollowTheAgentTableAsync),
    ("joined video status is not in effect: nothing in the shipped path builds or reads it yet (#351)", LiveCompositeStatusTests.NothingInTheShippedPathUsesTheStatusYetAsync),
    ("stage 2 codec enums map to the display enums one to one, and a value that is not known is refused (#351)", LiveCompositeStatusFromWpdV2Tests.EveryEnumValueIsMappedOneToOneAsync),
    ("stage 2 codec values that are not known are refused by the mapping (#351)", LiveCompositeStatusFromWpdV2Tests.AValueThatIsNotKnownIsRefusedAsync),
    ("stage 2 samples read by the codec are mapped to the values they stand for (#351)", LiveCompositeStatusFromWpdV2Tests.TheSamplesAreMappedToTheValuesTheyStandForAsync),
    ("stage 2 state that does not belong to the hello is refused by the mapping (#351)", LiveCompositeStatusFromWpdV2Tests.AStateThatDoesNotBelongToTheHelloIsRefusedAsync),
    ("stage 2 state that cannot be read keeps every hand step off (#351)", LiveCompositeStatusFromWpdV2Tests.AStateThatCannotBeReadKeepsEveryHandStepOffAsync),
    ("stage 2 hand step request of the screen is written as the sample request is (#351)", LiveCompositeStatusFromWpdV2Tests.ARequestOfTheScreenIsWrittenAsTheSampleRequestIsAsync),
    ("stage 2 picture is made from the picture answer only (#351)", LiveCompositeStatusFromWpdV2Tests.APictureIsMadeFromThePictureAnswerOnlyAsync),
    ("stage 2 mapping is the only place that knows both the display types and the codec types (#351)", LiveCompositeStatusFromWpdV2Tests.TheDependencyRunsOneWayAsync),
};

var failures = new List<string>();
if (args.SequenceEqual(new[] { "--review-store" }))
{
    tests = tests.Where(test => test.Run == OperatorReviewPersistenceAsync ||
        test.Run == OperatorReviewRejectionsAsync ||
        test.Run.Method.Name.StartsWith("ALeftoverTemporaryRecord", StringComparison.Ordinal)).ToArray();
}
if (args.SequenceEqual(new[] { "--journal-compatibility" }))
{
    tests = tests.Where(test => test.Run == LegacyAcknowledgementJournalAsync ||
        test.Run == LegacyJournalMigratesAsDualAsync || test.Run == CrashRestartRecoveryAsync).ToArray();
}
// The naming rule and the output folder of the operator app (#443, #453): only the tests of WpdExportNamingTests.
if (args.SequenceEqual(new[] { "--wpd-export-naming" }))
{
    tests = tests.Where(test => test.Run.Method.DeclaringType == typeof(WpdExportNamingTests)).ToArray();
}
// The output of the saved originals of a result without a composite (#458): only the tests of WpdOriginalsExportTests.
if (args.SequenceEqual(new[] { "--wpd-originals-export" }))
{
    tests = tests.Where(test => test.Run.Method.DeclaringType == typeof(WpdOriginalsExportTests)).ToArray();
}
// The folder of the export since #458 (a drive or a share, the app's own folders by any name, the checked write): only its tests.
if (args.SequenceEqual(new[] { "--wpd-export-destination" }))
{
    tests = tests.Where(test => test.Run.Method.DeclaringType == typeof(WpdExportNamingTests) &&
        test.Run.Method.Name.StartsWith("Destination", StringComparison.Ordinal)).ToArray();
}
// The remembered display preferences of the live grid (#459): only the tests of WpdDisplayPreferencesStoreTests.
if (args.SequenceEqual(new[] { "--wpd-display-preferences" }))
{
    tests = tests.Where(test => test.Run.Method.DeclaringType == typeof(WpdDisplayPreferencesStoreTests)).ToArray();
}
// The reader of the WPD dual v3 answers (#460 added the samples of one body of the two): only the tests of WpdCameraAgentProtocolV3Tests.
if (args.SequenceEqual(new[] { "--wpd-protocol-v3" }))
{
    tests = tests.Where(test => test.Run.Method.DeclaringType == typeof(WpdCameraAgentProtocolV3Tests)).ToArray();
}
// The placement of the two cameras (#463): the reader of rigLayout and of its presses, and the client that sends them.
if (args.SequenceEqual(new[] { "--wpd-rig-layout" }))
{
    tests = tests.Where(test =>
        (test.Run.Method.DeclaringType == typeof(WpdCameraAgentProtocolV3Tests) ||
            test.Run.Method.DeclaringType == typeof(WpdCameraAgentClientV3Tests)) &&
        test.Run.Method.Name.Contains("RigLayout", StringComparison.Ordinal)).ToArray();
}
if (args.SequenceEqual(new[] { "--seam-navigation" }))
{
    tests = tests.Where(test => test.Run == StitchSeamNavigationManifestReaderAsync).ToArray();
}
foreach (var test in tests)
{
    try
    {
        await test.Run();
        Console.WriteLine($"PASS {test.Name}");
    }
    catch (Exception exception)
    {
        failures.Add(test.Name);
        Console.Error.WriteLine($"FAIL {test.Name}: {exception}");
    }
}

Console.WriteLine($"Foundation tests: {tests.Length - failures.Count}/{tests.Length} passed.");
return failures.Count == 0 ? 0 : 1;

static OperatorReviewRecord PendingReview() => new()
{
    ResultId = "result-1", TransactionId = "transaction-1", ReviewKind = "OriginalsOnly",
    State = "Pending", UpdatedAtUtc = new DateTimeOffset(2026, 9, 21, 0, 0, 0, TimeSpan.Zero),
};

// Issue #266: the failure output of the tests prints Exception.ToString(), whose stack frames carry the source
// path from the PDB. Directory.Build.props maps the repository root to "/_/", so the path is not the absolute
// path of the machine that built the test. The messages below do not repeat the path they found.
static Task SourcePathsAreRelativeToRepositoryRootAsync()
{
    var file = new System.Diagnostics.StackTrace(fNeedFileInfo: true).GetFrame(0)?.GetFileName();
    Check.True(file is not null, "The stack trace has no source file name (is the PDB next to the test binary?).");
    Check.True(
        file!.StartsWith("/_/tests/m3/FoundationTests/", StringComparison.Ordinal),
        "A source path in a stack trace must be relative to the repository root (PathMap in Directory.Build.props).");

    string thrown;
    try
    {
        throw new InvalidOperationException("probe");
    }
    catch (InvalidOperationException exception)
    {
        thrown = exception.ToString();
    }
    var profile = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
    Check.True(
        string.IsNullOrEmpty(profile) || !thrown.Contains(profile, StringComparison.OrdinalIgnoreCase),
        "The text of an exception must not hold the user profile path.");
    return Task.CompletedTask;
}

static async Task StitchSeamNavigationManifestReaderAsync()
{
    await WithTemporaryRootAsync(root =>
    {
        var stitched = Path.Combine(root, "stitched.jpg");
        var manifest = Path.Combine(root, "stitch-job.manifest.json");
        File.WriteAllBytes(stitched, [1, 2, 3]);
        File.WriteAllText(manifest, StitchSeamManifest("13", "2"));
        var point = StitchSeamNavigationManifestReader.TryReadForStitchedOutput(stitched);
        Check.True(
            point is { XPixels: 13, YPixels: 2, OutputWidth: 26, OutputHeight: 6 },
            "The reader must expose the recorded crop-relative seam point and its exact output dimensions.");

        File.WriteAllText(manifest, StitchSeamManifest("\"13\"", "2"));
        Check.True(
            StitchSeamNavigationManifestReader.TryReadForStitchedOutput(stitched) is null,
            "A non-numeric seam coordinate must disable navigation without throwing.");

        File.WriteAllText(manifest, StitchSeamManifest("13", "2", duplicateX: true));
        Check.True(
            StitchSeamNavigationManifestReader.TryReadForStitchedOutput(stitched) is null,
            "A duplicate seam coordinate must not be accepted as metadata.");

        File.WriteAllText(manifest, StitchSeamManifest("13", "2", schemaVersion: "a0.stitch-job-manifest.v1"));
        Check.True(
            StitchSeamNavigationManifestReader.TryReadForStitchedOutput(stitched) is null,
            "A v1 manifest has no seam navigation contract and must not use a midpoint fallback.");
        File.WriteAllText(manifest, StitchSeamManifest("26", "2"));
        Check.True(StitchSeamNavigationManifestReader.TryReadForStitchedOutput(stitched) is null,
            "Out-of-bounds coordinates disable navigation.");
        File.WriteAllText(manifest, StitchSeamManifest("13", "2"));
        File.WriteAllBytes(stitched, [3, 2, 1]);
        Check.True(StitchSeamNavigationManifestReader.TryReadForStitchedOutput(stitched) is null,
            "Same-size output replacement is rejected by hash, not accepted by dimensions alone.");
        return Task.CompletedTask;
    });
}

static string StitchSeamManifest(string x, string y, bool duplicateX = false, string schemaVersion = "a0.stitch-job-manifest.v2")
{
    var duplicate = duplicateX ? ",\"xPixels\":14" : string.Empty;
    return $$"""{"schemaVersion":"{{schemaVersion}}","stitchJobId":"0123456789abcdef0123456789abcdef","captureTransactionId":"fedcba9876543210fedcba9876543210","inputs":[],"rigProfile":{},"engine":{},"output":{"relativePath":"stitched.jpg","sha256":"039058c6f2c0cb492c533b0a4d14ef77cc0f78abccced5287d84a1a2011cfb81","widthPixels":26,"heightPixels":6,"encodedSizeBytes":3},"seamNavigation":{"coordinateSystem":"StitchedOutputPixelCenter.v1","available":true,"xPixels":{{x}}{{duplicate}},"yPixels":{{y}}},"terminalResultState":"Succeeded","completedAtUtc":"2026-09-22T00:00:00Z","automaticRetryCount":0}""";
}

static async Task OperatorReviewPersistenceAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        var pending = PendingReview();
        var store = new FileOperatorReviewStore(root);
        var originalPath = Path.Combine(root, "original.jpg");
        var originalBytes = new byte[] { 1, 2, 3, 4 }; // Sentinel only, not a product JPEG.
        await File.WriteAllBytesAsync(originalPath, originalBytes);
        await store.SaveAsync(pending);
        Check.Equal(pending, (await new FileOperatorReviewStore(root).LoadAsync()).Single());
        var accepted = pending with { State = "Accepted", UpdatedAtUtc = pending.UpdatedAtUtc.AddMinutes(1) };
        await store.SaveAsync(accepted);
        await store.SaveAsync(accepted); // Exact idempotent replay never creates a new acceptance.
        Check.Equal(accepted, (await new FileOperatorReviewStore(root).LoadAsync()).Single());
        await Check.ThrowsAsync<InvalidDataException>(() => store.SaveAsync(pending));
        await store.SaveAsync(pending with { ResultId = "result-2", TransactionId = "transaction-2" });
        Check.Equal(2, (await store.LoadAsync()).Count);
        Check.SequenceEqual(originalBytes, await File.ReadAllBytesAsync(originalPath));
    });
}

static async Task OperatorReviewRejectionsAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        await File.WriteAllTextAsync(Path.Combine(root, "unpublished.partial"), "{}");
        await Check.ThrowsAsync<InvalidDataException>(() => new FileOperatorReviewStore(root).LoadAsync());
        Check.True(File.Exists(Path.Combine(root, "unpublished.partial")), "Incomplete metadata must remain available for diagnosis.");
    });
    await WithTemporaryRootAsync(async root =>
    {
        var store = new FileOperatorReviewStore(root);
        var pending = PendingReview();
        await Check.ThrowsAsync<InvalidDataException>(() => store.SaveAsync(pending with { State = "Accepted" }));
        await store.SaveAsync(pending);
        await Check.ThrowsAsync<InvalidDataException>(() => store.SaveAsync(pending with { TransactionId = "wrong" }));
        await Check.ThrowsAsync<InvalidDataException>(() => store.SaveAsync(pending with { ReviewKind = "Product" }));
        using (var competing = new FileStream(Path.Combine(root, ".review.lock"), FileMode.Open, FileAccess.ReadWrite, FileShare.None))
            await Check.ThrowsAsync<IOException>(() => store.SaveAsync(pending with { State = "Accepted" }));
        Check.Equal(pending, (await store.LoadAsync()).Single());
        await File.WriteAllTextAsync(Directory.GetFiles(root, "*.json").Single(), "{broken");
        await Check.ThrowsAsync<JsonException>(() => store.LoadAsync());
    });
}

static async Task DualHardwareAgentV2RoundTripAsync()
{
    var transactionId = Guid.ParseExact("0123456789abcdef0123456789abcdef", "N");
    var startedAtUtc = new DateTimeOffset(2026, 8, 14, 1, 2, 3, TimeSpan.Zero);
    var request = new DualHardwareCaptureRequest(
        transactionId,
        $@"C:\A0CameraStitcher\transactions\{transactionId:N}",
        DualCameraIdentitySnapshot.AnonymousTestSyntheticReady(),
        HardwareDualCaptureProfile.ApprovedSynthetic(),
        DualCameraRigProfile.ApprovedSynthetic(),
        new HardwareDualOperatorConfirmations(true, true, true, true, true),
        startedAtUtc,
        startedAtUtc + TimeSpan.FromSeconds(180));
    var terminal = new DualHardwareCaptureResult(
        transactionId,
        Array.AsReadOnly([
            new DualHardwareOriginalRecord("CAM-A", $@"{request.TransactionDirectory}\CAM-A\original.jpg", true, true),
            new DualHardwareOriginalRecord("CAM-B", $@"{request.TransactionDirectory}\CAM-B\original.jpg", true, true),
        ]),
        DualHardwareCaptureTerminalState.Succeeded,
        DualCameraFailureCode.None,
        new DualHardwareCaptureEvidence(
            DualHardwareCaptureTerminalState.Succeeded,
            request.IdentitySnapshot,
            request.CaptureProfileSnapshot.ProfileId,
            request.CaptureProfileSnapshot.Version,
            request.RigProfileSnapshot.ProfileId,
            request.RigProfileSnapshot.Version,
            request.StartedAtUtc,
            request.WatchdogDeadlineUtc,
            request.StartedAtUtc + TimeSpan.FromSeconds(20),
            true,
            true,
            true,
            true,
            0));
    var operationsSeen = new List<string>();
    var transport = new RecordingHardwareTransport(requestJson =>
    {
        using var document = JsonDocument.Parse(requestJson);
        var root = document.RootElement;
        Check.Equal(DualHardwareCameraAgentProtocol.SchemaVersion, root.GetProperty("schemaVersion").GetString());
        Check.False(root.GetProperty("simulation").GetBoolean(), "Dual hardware Agent requests must never be simulation requests.");
        var requestId = root.GetProperty("requestId").GetString()!;
        var operation = root.GetProperty("operation").GetString()!;
        operationsSeen.Add(operation);
        var payload = root.GetProperty("payload");
        if (operation == "start-reserved-pair")
        {
            var transaction = payload.GetProperty("transaction");
            static string FieldSet(JsonElement element) => string.Join(",",
                element.EnumerateObject().Select(property => property.Name).Order(StringComparer.Ordinal));
            Check.Equal(
                "captureProfileSnapshot,identitySnapshot,operatorConfirmations,rigProfileSnapshot,startedAtUtc,transactionDirectory,transactionId,watchdogDeadlineUtc",
                FieldSet(transaction));
            Check.Equal("expiresAtUtc,observedAtUtc,reasonCode,status",
                FieldSet(transaction.GetProperty("identitySnapshot")));
            Check.False(transaction.GetProperty("identitySnapshot").TryGetProperty("isReady", out _),
                "Computed identity readiness must not cross the Native protocol boundary.");
            Check.Equal("approvedAtUtc,bodies,profileId,schemaVersion,status,validUntilUtc,version",
                FieldSet(transaction.GetProperty("captureProfileSnapshot")));
            Check.Equal(
                "assessedAtUtc,cameraAliases,cameraBToCameraA,crop,expectedInputHeight,expectedInputWidth,layout,measuredAtUtc,profileId,provenance,schemaVersion,status,validUntilUtc,version",
                FieldSet(transaction.GetProperty("rigProfileSnapshot")));
            Check.Equal(
                "bothCardsConfirmedEmpty,captureProfileFrozen,identitySnapshotApproved,liveViewStoppedAndClosed,rigProfileFrozen",
                FieldSet(transaction.GetProperty("operatorConfirmations")));
            Check.False(transaction.GetProperty("operatorConfirmations").TryGetProperty("allConfirmed", out _),
                "Computed confirmation state must not cross the Native protocol boundary.");
            Check.Equal("2026-08-14T01:02:03+00:00", transaction.GetProperty("startedAtUtc").GetString());
            Check.Equal("2026-08-14T01:05:03+00:00", transaction.GetProperty("watchdogDeadlineUtc").GetString());
        }
        return operation switch
        {
            "get-dual-capabilities" => DualHardwareCapabilitiesResponseJson(requestId),
            "reserve-pair-transaction" => DualHardwareResponseJson(requestId, true, "PairTransactionReserved", new
            {
                transactionId = payload.GetProperty("transactionId").GetString(),
                accepted = true,
            }),
            "start-reserved-pair" => DualHardwareResponseJson(requestId, true, "PairDispatchAccepted", new
            {
                transactionId = payload.GetProperty("transaction").GetProperty("transactionId").GetString(),
                dispatchState = "ResponseUnknown",
                result = (object?)null,
            }),
            "get-pair-transaction-result" => DualHardwareResponseJson(requestId, true, "PairTransactionFound", new
            {
                transactionId = payload.GetProperty("transactionId").GetString(),
                found = true,
                result = terminal,
            }),
            "close-reserved-pair-transaction" => DualHardwareResponseJson(
                requestId,
                true,
                "PairTransactionClosedBeforeDispatch",
                new
                {
                    transactionId = payload.GetProperty("transactionId").GetString(),
                    closedBeforeDispatch = true,
                }),
            _ => throw new InvalidOperationException($"Unexpected Dual Agent operation: {operation}"),
        };
    });
    var operations = new DualHardwareCameraAgentOperations(transport);

    Check.True(await operations.ReservePairTransactionAsync(transactionId, default), "The pair reservation must be accepted once.");
    var dispatch = await operations.StartReservedPairAsync(request, default);
    Check.Equal(DualHardwareDispatchState.ResponseUnknown, dispatch.State);
    Check.True(dispatch.Result is null, "A response-unknown dispatch must not forge a terminal result.");
    var queried = await operations.QueryPairTransactionAsync(transactionId, default);
    Check.Equal(DualHardwarePairQueryState.Terminal, queried.State);
    Check.True(queried.Result is not null, "The same transaction query must return its terminal journal.");
    Check.Equal(transactionId, queried.Result!.TransactionId);
    Check.Equal(DualHardwareCaptureTerminalState.Succeeded, queried.Result.TerminalState);
    var closed = await operations.CloseReservedPairTransactionAsync(transactionId, default);
    Check.Equal(DualHardwareCloseState.ClosedBeforeDispatch, closed);

    var closeRequestId = "request-negative-close";
    var rejectedClose = DualHardwareResponseJson(
        closeRequestId,
        false,
        "PairCloseRejected",
        new
        {
            transactionId = transactionId.ToString("N"),
            closedBeforeDispatch = false,
        });
    Check.Throws<HardwareCameraAgentRemoteException>(() =>
        DualHardwareCameraAgentProtocolCodec.DeserializeCloseResponse(
            rejectedClose, closeRequestId, transactionId));
    var mismatchedClose = DualHardwareResponseJson(
        closeRequestId,
        true,
        "PairTransactionClosedBeforeDispatch",
        new
        {
            transactionId = Guid.ParseExact("22222222222222222222222222222222", "N").ToString("N"),
            closedBeforeDispatch = true,
        });
    Check.ThrowsHardwareProtocol("TransactionIdMismatch", () =>
        DualHardwareCameraAgentProtocolCodec.DeserializeCloseResponse(
            mismatchedClose, closeRequestId, transactionId));
    foreach (var forged in new[]
    {
        DualHardwareResponseJson(
            closeRequestId,
            true,
            "PairTransactionClosedBeforeDispatch",
            new
            {
                transactionId = transactionId.ToString("N"),
                closedBeforeDispatch = false,
            }),
        DualHardwareResponseJson(
            closeRequestId,
            true,
            "PairTransactionFound",
            new
            {
                transactionId = transactionId.ToString("N"),
                closedBeforeDispatch = true,
            }),
    })
    {
        Check.ThrowsHardwareProtocol("ForgedPairClose", () =>
            DualHardwareCameraAgentProtocolCodec.DeserializeCloseResponse(
                forged, closeRequestId, transactionId));
    }
    Check.SequenceEqual(
        new[]
        {
            "get-dual-capabilities",
            "reserve-pair-transaction",
            "start-reserved-pair",
            "get-pair-transaction-result",
            "close-reserved-pair-transaction",
        },
        operationsSeen);
}

static async Task DualHardwareAgentV2NegativesAsync()
{
    var transactionId = Guid.ParseExact("11111111111111111111111111111111", "N");
    var retryTransport = new RecordingHardwareTransport(requestJson =>
    {
        using var request = JsonDocument.Parse(requestJson);
        return DualHardwareCapabilitiesResponseJson(
            request.RootElement.GetProperty("requestId").GetString()!,
            automaticRetryCount: 1);
    });
    var retryOperations = new DualHardwareCameraAgentOperations(retryTransport);
    await Check.ThrowsAsync<HardwareProtocolViolationException>(
        () => retryOperations.ReservePairTransactionAsync(transactionId, default));
    Check.Equal(1, retryTransport.RequestCount);

    var requestId = "request-negative-query";
    var anotherTransaction = Guid.ParseExact("22222222222222222222222222222222", "N");
    var mismatched = DualHardwareResponseJson(requestId, true, "PairTransactionFound", new
    {
        transactionId = anotherTransaction.ToString("N"),
        found = true,
        result = (object?)null,
    });
    Check.ThrowsHardwareProtocol(
        "TransactionIdMismatch",
        () => DualHardwareCameraAgentProtocolCodec.DeserializeQueryResponse(
            mismatched,
            requestId,
            transactionId));

    var validNotFound = DualHardwareResponseJson(requestId, false, "PairTransactionNotFound", new
    {
        transactionId = transactionId.ToString("N"),
        found = false,
        result = (object?)null,
    });
    var reserved = DualHardwareResponseJson(requestId, false, "PairTransactionReserved", new
    {
        transactionId = transactionId.ToString("N"),
        found = true,
        result = (object?)null,
    });
    var reservedOutcome = DualHardwareCameraAgentProtocolCodec.DeserializeQueryResponse(
        reserved,
        requestId,
        transactionId);
    Check.Equal(DualHardwarePairQueryState.Reserved, reservedOutcome.State);
    Check.True(reservedOutcome.Result is null, "A Reserved query must not forge a terminal result.");
    var notFoundOutcome = DualHardwareCameraAgentProtocolCodec.DeserializeQueryResponse(
        validNotFound,
        requestId,
        transactionId);
    Check.Equal(DualHardwarePairQueryState.NotFound, notFoundOutcome.State);
    Check.True(notFoundOutcome.Result is null, "A not-found query must not forge a terminal result.");
    var closedQuery = DualHardwareResponseJson(
        requestId,
        true,
        "PairTransactionClosedBeforeDispatch",
        new
        {
            transactionId = transactionId.ToString("N"),
            found = true,
            result = (object?)null,
        });
    var closedOutcome = DualHardwareCameraAgentProtocolCodec.DeserializeQueryResponse(
        closedQuery,
        requestId,
        transactionId);
    Check.Equal(DualHardwarePairQueryState.ClosedBeforeDispatch, closedOutcome.State);
    Check.True(closedOutcome.Result is null, "A close tombstone query must not forge a capture result.");

    var inconsistentReserved = DualHardwareResponseJson(requestId, false, "PairTransactionReserved", new
    {
        transactionId = transactionId.ToString("N"),
        found = false,
        result = (object?)null,
    });
    Check.ThrowsHardwareProtocol(
        "InvalidPairQuery",
        () => DualHardwareCameraAgentProtocolCodec.DeserializeQueryResponse(
            inconsistentReserved,
            requestId,
            transactionId));
    var forgedTerminal = DualHardwareResponseJson(requestId, true, "PairTransactionFound", new
    {
        transactionId = transactionId.ToString("N"),
        found = true,
        result = (object?)null,
    });
    Check.ThrowsHardwareProtocol(
        "InvalidPairQuery",
        () => DualHardwareCameraAgentProtocolCodec.DeserializeQueryResponse(
            forgedTerminal,
            requestId,
            transactionId));
    foreach (var (terminalState, failureCode) in new[]
    {
        (DualHardwareCaptureTerminalState.ResponseUnknown, DualCameraFailureCode.AgentResponseUnknown),
        (DualHardwareCaptureTerminalState.HardwarePending, DualCameraFailureCode.HardwarePending),
    })
    {
        var nonTerminalResult = new DualHardwareCaptureResult(
            transactionId,
            Array.Empty<DualHardwareOriginalRecord>(),
            terminalState,
            failureCode,
            new DualHardwareCaptureEvidence(
                terminalState,
                DualCameraIdentitySnapshot.AnonymousTestSyntheticReady(),
                "anonymous-capture-v2",
                "v2",
                "anonymous-rig-v2",
                "v2",
                DateTimeOffset.UnixEpoch,
                DateTimeOffset.UnixEpoch.AddSeconds(180),
                DateTimeOffset.UnixEpoch.AddSeconds(1),
                false,
                true,
                false,
                false,
                0));
        var forgedNonTerminal = DualHardwareResponseJson(requestId, true, "PairTransactionFound", new
        {
            transactionId = transactionId.ToString("N"),
            found = true,
            result = nonTerminalResult,
        });
        Check.ThrowsHardwareProtocol(
            "InvalidPairQuery",
            () => DualHardwareCameraAgentProtocolCodec.DeserializeQueryResponse(
                forgedNonTerminal,
                requestId,
                transactionId));
    }
    var schemaField = $"\"schemaVersion\":\"{DualHardwareCameraAgentProtocol.SchemaVersion}\"";
    var duplicateField = validNotFound.Replace(
        schemaField,
        $"{schemaField},{schemaField}",
        StringComparison.Ordinal);
    Check.ThrowsHardwareProtocol(
        "DuplicateField",
        () => DualHardwareCameraAgentProtocolCodec.DeserializeQueryResponse(
            duplicateField,
            requestId,
            transactionId));
}

static Task DualHardwareAgentV2AdditiveCapabilitiesAsync()
{
    const string requestId = "request-additive-capability";
    const string existingSequence =
        "\"start-reserved-pair\",\"get-pair-transaction-result\"";
    const string additiveSequence =
        "\"start-reserved-pair\",\"start-reserved-capture-recovery-only\"," +
        "\"get-pair-transaction-result\"";
    var additive = DualHardwareCapabilitiesResponseJson(requestId).Replace(
        existingSequence,
        additiveSequence,
        StringComparison.Ordinal);
    Check.False(additive == DualHardwareCapabilitiesResponseJson(requestId),
        "The additive-capability fixture must contain the new operation.");
    var accepted = DualHardwareCameraAgentProtocolCodec.DeserializeCapabilitiesResponse(
        additive,
        requestId);
    Check.True(
        accepted.SupportedOperations.Contains(
            DualHardwareCameraAgentProtocol.Operations.StartReservedCaptureRecoveryOnly,
            StringComparer.Ordinal),
        "A safe additive operation must not disable the ordinary Dual workflow.");

    var duplicate = additive.Replace(
        "\"start-reserved-capture-recovery-only\"",
        "\"start-reserved-capture-recovery-only\",\"start-reserved-capture-recovery-only\"",
        StringComparison.Ordinal);
    Check.ThrowsHardwareProtocol(
        "UnsupportedDualCapabilities",
        () => DualHardwareCameraAgentProtocolCodec.DeserializeCapabilitiesResponse(
            duplicate,
            requestId));
    return Task.CompletedTask;
}

static async Task DualHardwareCaptureRecoveryOnlyProtocolAsync()
{
    var transactionId = Guid.ParseExact("11223344556677889900aabbccddeeff", "N");
    var startedAtUtc = new DateTimeOffset(2026, 8, 14, 1, 2, 3, TimeSpan.Zero);
    var captureOnlyProfile = new HardwareDualCaptureRecoveryOnlyProfile(
        "a0.dual-capture-profile.operator-approved.v1",
        "DualCamera",
        "Nikon D810",
        "JPEG Fine",
        "L",
        "7360x4912",
        false,
        false,
        false,
        HardwareDualCaptureRecoveryOnlyProfile.RequiredApprovalBasis);
    var request = new DualHardwareCaptureRecoveryOnlyRequest(
        transactionId,
        $@"C:\A0CameraStitcher\transactions\{transactionId:N}",
        DualCameraIdentitySnapshot.AnonymousTestSyntheticReady(),
        captureOnlyProfile,
        new HardwareDualCaptureRecoveryOnlyConfirmations(true, true, true, true, true),
        startedAtUtc,
        startedAtUtc + TimeSpan.FromSeconds(180));

    var captureOnlyEnvelope = DualHardwareCameraAgentProtocolCodec.CreateCaptureRecoveryOnlyStartRequest(
        request, "capture-recovery-only-start");
    using (var document = JsonDocument.Parse(DualHardwareCameraAgentProtocolCodec.SerializeRequest(captureOnlyEnvelope)))
    {
        var transaction = document.RootElement.GetProperty("payload").GetProperty("transaction");
        static string Fields(JsonElement value) => string.Join(",", value.EnumerateObject()
            .Select(property => property.Name).Order(StringComparer.Ordinal));
        Check.Equal("captureProfileSnapshot,identitySnapshot,operatorConfirmations,startedAtUtc,transactionDirectory,transactionId,watchdogDeadlineUtc",
            Fields(transaction));
        Check.Equal("bothCardsConfirmedEmpty,captureProfileFrozen,captureRecoveryOnlyApproved,identitySnapshotApproved,liveViewStoppedAndClosed",
            Fields(transaction.GetProperty("operatorConfirmations")));
        Check.Equal(
            "actualShutterSynchronizationGuaranteed,approvalBasis,automaticRetryApproved,cameraMode,cameraModel,cameraSettingWritesApproved,imageFormat,imageSize,pixelDimensions,schemaVersion",
            Fields(transaction.GetProperty("captureProfileSnapshot")));
        Check.False(transaction.TryGetProperty("rigProfileSnapshot", out _),
            "CaptureRecoveryOnly must not serialize a rig profile.");
        Check.Equal(
            DualHardwareCameraAgentProtocol.CaptureRecoveryOnlySchemaVersion,
            document.RootElement.GetProperty("schemaVersion").GetString());
        Check.Equal("start-reserved-capture-recovery-only", document.RootElement.GetProperty("operation").GetString());
    }

    var ordinary = new DualHardwareCaptureRequest(
        transactionId,
        request.TransactionDirectory,
        request.IdentitySnapshot,
        HardwareDualCaptureProfile.ApprovedSynthetic(),
        DualCameraRigProfile.ApprovedSynthetic(),
        new HardwareDualOperatorConfirmations(true, true, true, true, true),
        startedAtUtc,
        startedAtUtc + TimeSpan.FromSeconds(180));
    using (var document = JsonDocument.Parse(DualHardwareCameraAgentProtocolCodec.SerializeRequest(
        DualHardwareCameraAgentProtocolCodec.CreateStartRequest(ordinary, "ordinary-start"))))
    {
        var transaction = document.RootElement.GetProperty("payload").GetProperty("transaction");
        Check.True(transaction.TryGetProperty("rigProfileSnapshot", out _),
            "The ordinary start schema must remain rig-bound.");
        Check.False(transaction.GetProperty("operatorConfirmations").TryGetProperty("captureRecoveryOnlyApproved", out _),
            "The ordinary start schema must not gain a CaptureRecoveryOnly confirmation.");
    }

    var rejectedApproval = request with
    {
        OperatorConfirmations = request.OperatorConfirmations with { CaptureRecoveryOnlyApproved = false },
    };
    Check.ThrowsHardwareProtocol("InvalidPairRequest", () =>
        DualHardwareCameraAgentProtocolCodec.CreateCaptureRecoveryOnlyStartRequest(rejectedApproval));

    foreach (var rejectedProfile in new[]
    {
        captureOnlyProfile with { CameraMode = "SingleCamera" },
        captureOnlyProfile with { CameraSettingWritesApproved = true },
        captureOnlyProfile with { AutomaticRetryApproved = true },
        captureOnlyProfile with { ActualShutterSynchronizationGuaranteed = true },
        captureOnlyProfile with { ApprovalBasis = "" },
        captureOnlyProfile with { ApprovalBasis = "operator-approved-test" },
        captureOnlyProfile with { ApprovalBasis = "D810-serial-123456" },
        captureOnlyProfile with { ApprovalBasis = @"C:\operator\approval.json" },
        captureOnlyProfile with { ApprovalBasis = "operator-name-approved" },
    })
    {
        Check.Throws<DualCameraFlowException>(() =>
            DualHardwareCameraAgentProtocolCodec.CreateCaptureRecoveryOnlyStartRequest(
                request with { CaptureProfileSnapshot = rejectedProfile }));
    }

    var terminal = new
    {
        transactionId = transactionId.ToString("N"),
        capturePurpose = "CaptureRecoveryOnly",
        stitchOutcome = "Pending",
        a0QualityApproval = "Unapproved",
        originals = Array.Empty<object>(),
        terminalState = "Succeeded",
        failureCode = "None",
        evidence = new
        {
            terminalState = "Succeeded",
            identitySnapshot = new
            {
                status = "Ready",
                reasonCode = "anonymous-test-ready",
                observedAtUtc = "2026-08-14T00:00:00+00:00",
                expiresAtUtc = "2026-08-15T00:00:00+00:00",
            },
            captureProfileSchemaVersion = captureOnlyProfile.SchemaVersion,
            captureProfileApprovalBasis = captureOnlyProfile.ApprovalBasis,
            cameraModel = captureOnlyProfile.CameraModel,
            imageFormat = captureOnlyProfile.ImageFormat,
            imageSize = captureOnlyProfile.ImageSize,
            pixelDimensions = captureOnlyProfile.PixelDimensions,
            watchdogStartedAtUtc = "2026-08-14T00:00:00+00:00",
            watchdogDeadlineUtc = "2026-08-14T00:03:00+00:00",
            completedAtUtc = "2026-08-14T00:01:00+00:00",
            watchdogCompletedInTime = true,
            liveViewStopAndCloseConfirmed = true,
            exactDeleteConfirmedForEveryRetainedOriginal = true,
            bothSpoolsEmptyAfter = true,
            automaticRetryCount = 0,
        },
    };
    var startResponse = DualHardwareResponseJson("capture-recovery-only-start", true, "PairDispatchAccepted", new
    {
        transactionId = transactionId.ToString("N"),
        dispatchState = "Completed",
        result = terminal,
    }, DualHardwareCameraAgentProtocol.CaptureRecoveryOnlySchemaVersion);
    var start = DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyStartResponse(
        startResponse, "capture-recovery-only-start", transactionId);
    Check.Equal(DualHardwareDispatchState.Completed, start.State);
    Check.Equal("Pending", start.Result!.StitchOutcome);

    var confirmedUndispatchedResponse = DualHardwareResponseJson(
        "capture-recovery-only-undispatched", true, "PairDispatchAccepted", new
        {
            transactionId = transactionId.ToString("N"),
            dispatchState = "ConfirmedUndispatched",
            result = (object?)null,
            preflightBlock = new
            {
                state = "HardwarePending",
                bindingInvalidationReason = "None",
                requiresRebinding = false,
                hostTerminalAfterReservationClose = false,
            },
        }, DualHardwareCameraAgentProtocol.CaptureRecoveryOnlySchemaVersion);
    var confirmedUndispatched =
        DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyStartResponse(
            confirmedUndispatchedResponse,
            "capture-recovery-only-undispatched",
            transactionId);
    Check.Equal(
        DualHardwareDispatchState.ConfirmedUndispatched,
        confirmedUndispatched.State);
    Check.True(confirmedUndispatched.Result is null,
        "ConfirmedUndispatched must not forge a CaptureRecoveryOnly terminal result.");
    var undispatchedWithoutBlock = confirmedUndispatchedResponse.Replace(
        ",\"preflightBlock\":{\"state\":\"HardwarePending\",\"bindingInvalidationReason\":\"None\",\"requiresRebinding\":false,\"hostTerminalAfterReservationClose\":false}",
        string.Empty,
        StringComparison.Ordinal);
    Check.ThrowsHardwareProtocol("InvalidPairDispatch", () =>
        DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyStartResponse(
            undispatchedWithoutBlock,
            "capture-recovery-only-undispatched",
            transactionId));

    var ordinaryConfirmedUndispatchedResponse = DualHardwareResponseJson(
        "ordinary-undispatched", true, "PairDispatchAccepted", new
        {
            transactionId = transactionId.ToString("N"),
            dispatchState = "ConfirmedUndispatched",
            result = (object?)null,
            preflightBlock = new
            {
                state = "HardwarePending",
                bindingInvalidationReason = "None",
                requiresRebinding = false,
                hostTerminalAfterReservationClose = false,
            },
        });
    Check.ThrowsHardwareProtocol("InvalidPayload", () =>
        DualHardwareCameraAgentProtocolCodec.DeserializeStartResponse(
            ordinaryConfirmedUndispatchedResponse,
            "ordinary-undispatched",
            transactionId));

    var forgedUndispatchedWithResult = startResponse
        .Replace("\"dispatchState\":\"Completed\"",
            "\"dispatchState\":\"ConfirmedUndispatched\"",
            StringComparison.Ordinal);
    Check.ThrowsHardwareProtocol("InvalidPairDispatch", () =>
        DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyStartResponse(
            forgedUndispatchedWithResult,
            "capture-recovery-only-start",
            transactionId));

    var queryResponse = DualHardwareResponseJson("capture-recovery-only-query", true, "PairTransactionFound", new
    {
        transactionId = transactionId.ToString("N"),
        found = true,
        result = terminal,
    }, DualHardwareCameraAgentProtocol.CaptureRecoveryOnlySchemaVersion);
    var query = DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyQueryResponse(
        queryResponse, "capture-recovery-only-query", transactionId);
    Check.Equal(DualHardwarePairQueryState.Terminal, query.State);
    Check.Equal("Unapproved", query.Result!.A0QualityApproval);

    var fatalReservedQueryResponse = DualHardwareResponseJson(
        "capture-recovery-only-reserved-fatal", false, "PairTransactionReserved", new
        {
            transactionId = transactionId.ToString("N"),
            found = true,
            result = (object?)null,
            preflightBlock = new
            {
                state = "CleanupUnconfirmed",
                bindingInvalidationReason = "SdkError",
                requiresRebinding = true,
                hostTerminalAfterReservationClose = true,
            },
        }, DualHardwareCameraAgentProtocol.CaptureRecoveryOnlySchemaVersion);
    var fatalReservedQuery = DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyQueryResponse(
        fatalReservedQueryResponse, "capture-recovery-only-reserved-fatal", transactionId);
    Check.Equal(DualHardwarePairQueryState.Reserved, fatalReservedQuery.State);
    Check.Equal(DualBindingInvalidationReason.SdkError,
        fatalReservedQuery.PreflightBlock!.BindingInvalidationReason);

    var legacyReservedQueryResponse = DualHardwareResponseJson(
        "capture-recovery-only-reserved-legacy", false, "PairTransactionReserved", new
        {
            transactionId = transactionId.ToString("N"),
            found = true,
            result = (object?)null,
        }, DualHardwareCameraAgentProtocol.CaptureRecoveryOnlySchemaVersion);
    Check.Equal(DualHardwarePairQueryState.Reserved,
        DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyQueryResponse(
            legacyReservedQueryResponse, "capture-recovery-only-reserved-legacy", transactionId).State);

    var forgedTerminalBlock = queryResponse.Replace(
        "\"result\":{",
        "\"preflightBlock\":{\"state\":\"BindingInvalidated\",\"bindingInvalidationReason\":\"SdkError\",\"requiresRebinding\":true,\"hostTerminalAfterReservationClose\":true},\"result\":{",
        StringComparison.Ordinal);
    Check.ThrowsHardwareProtocol("InvalidPairQuery", () =>
        DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyQueryResponse(
            forgedTerminalBlock, "capture-recovery-only-query", transactionId));

    var unsafeApprovalResult = queryResponse.Replace(
        HardwareDualCaptureRecoveryOnlyProfile.RequiredApprovalBasis,
        "operator-approved-test",
        StringComparison.Ordinal);
    Check.ThrowsHardwareProtocol("InvalidCaptureRecoveryOnlyResult", () =>
        DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyQueryResponse(
            unsafeApprovalResult, "capture-recovery-only-query", transactionId));

    var rigMixedResult = queryResponse.Replace(
        "\"pixelDimensions\":\"7360x4912\",",
        "\"pixelDimensions\":\"7360x4912\",\"profileId\":\"unexpected-rig\",",
        StringComparison.Ordinal);
    Check.ThrowsHardwareProtocol("InvalidPayload", () =>
        DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyQueryResponse(
            rigMixedResult, "capture-recovery-only-query", transactionId));

    var legacyOnlyTransport = new RecordingHardwareTransport(requestJson =>
    {
        using var document = JsonDocument.Parse(requestJson);
        return DualHardwareCapabilitiesResponseJson(document.RootElement.GetProperty("requestId").GetString()!);
    });
    var legacyOnly = (IDualHardwareCaptureRecoveryOnlyOperations)new DualHardwareCameraAgentOperations(legacyOnlyTransport);
    await Check.ThrowsAsync<HardwareProtocolViolationException>(() =>
        legacyOnly.StartReservedCaptureRecoveryOnlyAsync(request, default));

    var ordinaryUnavailableTransport = new RecordingHardwareTransport(requestJson =>
    {
        using var document = JsonDocument.Parse(requestJson);
        var root = document.RootElement;
        var requestId = root.GetProperty("requestId").GetString()!;
        return root.GetProperty("operation").GetString() switch
        {
            DualHardwareCameraAgentProtocol.Operations.GetCapabilities =>
                DualHardwareCapabilitiesResponseJson(requestId),
            DualHardwareCameraAgentProtocol.Operations.StartReservedPair =>
                DualHardwareResponseJson(requestId, false, "PairDispatcherUnavailable", new
                {
                    transactionId = transactionId.ToString("N"),
                    dispatchStarted = false,
                }),
            _ => throw new InvalidOperationException("Unexpected ordinary-unavailable operation."),
        };
    });
    var ordinaryUnavailable =
        (IDualHardwareCaptureOperations)new DualHardwareCameraAgentOperations(
            ordinaryUnavailableTransport);
    await Check.ThrowsAsync<HardwareCameraAgentRemoteException>(() =>
        ordinaryUnavailable.StartReservedPairAsync(ordinary, default));
    Check.Equal(2, ordinaryUnavailableTransport.RequestCount);
}

static Task DualHardwareCaptureRecoveryOnlyBindingInvalidationReasonWireFormatAsync()
{
    // The envelope below (schemaVersion/marker/requestId/success/resultCode) is
    // synthesized by this test via DualHardwareResponseJson; only the inlined
    // "result" JSON text is the Agent's actual raw bytes -- captured verbatim
    // from a real terminal result (transaction 020a434c..., #224, 操作 PC-1
    // 2026-10-06). The Agent's native wire format writes
    // DualBindingInvalidationReason::None as an empty string, not the name "None"
    // (dual_identity_session_binding.cpp / dual_hardware_camera_agent.cpp). Before
    // the fix, this exact payload made both the query and start response decoders
    // throw InvalidPayload, which left the operator stuck in same-ID pending
    // forever even though the journal already recorded a legitimate Failed result.
    const string agentTerminalJson =
        """{"transactionId":"020a434cd48749339e0ff2faa832b820","capturePurpose":"CaptureRecoveryOnly","stitchOutcome":"Pending","a0QualityApproval":"Unapproved","originals":[],"terminalState":"Failed","failureCode":"CaptureCameraA","evidence":{"terminalState":"Failed","identitySnapshot":{"expiresAtUtc":"2026-10-06T05:48:35.1395659+00:00","observedAtUtc":"2026-10-06T05:43:35.1395659+00:00","reasonCode":"same_agent_operator_binding","status":"Ready"},"captureProfileSchemaVersion":"a0.dual-capture-profile.operator-approved.v1","captureProfileApprovalBasis":"operator-approved-capture-recovery-only-v1","cameraModel":"Nikon D810","imageFormat":"JPEG Fine","imageSize":"L","pixelDimensions":"7360x4912","bindingInvalidationReason":"","watchdogStartedAtUtc":"2026-10-06T05:43:35.1413652+00:00","watchdogDeadlineUtc":"2026-10-06T05:46:35.1413652+00:00","completedAtUtc":"2026-10-06T05:43:39.3127834Z","watchdogCompletedInTime":true,"liveViewStopAndCloseConfirmed":true,"exactDeleteConfirmedForEveryRetainedOriginal":false,"bothSpoolsEmptyAfter":false,"automaticRetryCount":0}}""";

    var transactionId = Guid.ParseExact("020a434cd48749339e0ff2faa832b820", "N");
    using (var fixtureDocument = JsonDocument.Parse(agentTerminalJson))
    {
        var fixtureResult = fixtureDocument.RootElement;

        var startResponse = DualHardwareResponseJson(
            "recovery-only-agent-fixture-start", true, "PairDispatchAccepted", new
            {
                transactionId = transactionId.ToString("N"),
                dispatchState = "Completed",
                result = fixtureResult,
            }, DualHardwareCameraAgentProtocol.CaptureRecoveryOnlySchemaVersion);
        var start = DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyStartResponse(
            startResponse, "recovery-only-agent-fixture-start", transactionId);
        Check.Equal(DualHardwareDispatchState.Completed, start.State);
        Check.Equal(DualHardwareCaptureTerminalState.Failed, start.Result!.TerminalState);
        Check.Equal(DualCameraFailureCode.CaptureCameraA, start.Result.FailureCode);
        Check.Equal(0, start.Result.Originals.Count);
        Check.Equal(DualBindingInvalidationReason.None, start.Result.Evidence.BindingInvalidationReason);

        var queryResponse = DualHardwareResponseJson(
            "recovery-only-agent-fixture-query", true, "PairTransactionFound", new
            {
                transactionId = transactionId.ToString("N"),
                found = true,
                result = fixtureResult,
            }, DualHardwareCameraAgentProtocol.CaptureRecoveryOnlySchemaVersion);
        var query = DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyQueryResponse(
            queryResponse, "recovery-only-agent-fixture-query", transactionId);
        Check.Equal(DualHardwarePairQueryState.Terminal, query.State);
        Check.Equal(DualHardwareCaptureTerminalState.Failed, query.Result!.TerminalState);
        Check.Equal(DualCameraFailureCode.CaptureCameraA, query.Result.FailureCode);
        Check.Equal(0, query.Result.Originals.Count);
        Check.Equal(DualBindingInvalidationReason.None, query.Result.Evidence.BindingInvalidationReason);
    }

    // Boundary coverage for the reader: "None" and "SdkError" are readable (as
    // before the fix), "" and a missing property both collapse to None (the
    // fix itself), and an unknown name stays a protocol violation -- it must
    // never silently default to None.
    var boundaryTransactionId = Guid.NewGuid();
    foreach (var (token, expected) in new (string? Token, DualBindingInvalidationReason Expected)[]
    {
        ("None", DualBindingInvalidationReason.None),
        ("", DualBindingInvalidationReason.None),
        (null, DualBindingInvalidationReason.None),
        ("SdkError", DualBindingInvalidationReason.SdkError),
    })
    {
        var terminalJson = BuildRecoveryOnlyTerminalJson(boundaryTransactionId, token);
        using var document = JsonDocument.Parse(terminalJson);
        var response = DualHardwareResponseJson(
            "recovery-only-binding-boundary", true, "PairTransactionFound", new
            {
                transactionId = boundaryTransactionId.ToString("N"),
                found = true,
                result = document.RootElement,
            }, DualHardwareCameraAgentProtocol.CaptureRecoveryOnlySchemaVersion);
        var outcome = DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyQueryResponse(
            response, "recovery-only-binding-boundary", boundaryTransactionId);
        Check.Equal(expected, outcome.Result!.Evidence.BindingInvalidationReason);
    }

    // Unknown name -- always a violation, never a silent fallback to None.
    AssertRecoveryOnlyBindingReasonRejected(boundaryTransactionId, "Bogus");

    // Enum.Parse/Enum.TryParse would accept all of these (a bare numeric token,
    // a comma-separated flag-style list, and whitespace-padded names via
    // trimming), but none of them is a name the Agent's wire format defines, so
    // the reader must reject them exactly like any other unknown string (#224
    // review M-1).
    AssertRecoveryOnlyBindingReasonRejected(boundaryTransactionId, "2");
    AssertRecoveryOnlyBindingReasonRejected(boundaryTransactionId, "None, SdkError");
    AssertRecoveryOnlyBindingReasonRejected(boundaryTransactionId, " SdkError ");

    // A literal JSON null (as opposed to a missing property, which is read as
    // the record's own None default) is not a JSON string and must fail the
    // same way any other wrong-kind token does.
    var nullJson = BuildRecoveryOnlyTerminalJsonRaw(boundaryTransactionId, "null");
    using (var nullDocument = JsonDocument.Parse(nullJson))
    {
        var nullResponse = DualHardwareResponseJson(
            "recovery-only-binding-boundary-null", true, "PairTransactionFound", new
            {
                transactionId = boundaryTransactionId.ToString("N"),
                found = true,
                result = nullDocument.RootElement,
            }, DualHardwareCameraAgentProtocol.CaptureRecoveryOnlySchemaVersion);
        Check.ThrowsHardwareProtocol("InvalidPayload", () =>
            DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyQueryResponse(
                nullResponse, "recovery-only-binding-boundary-null", boundaryTransactionId));
    }

    return Task.CompletedTask;

    void AssertRecoveryOnlyBindingReasonRejected(Guid transactionId, string invalidToken)
    {
        var json = BuildRecoveryOnlyTerminalJson(transactionId, invalidToken);
        using var document = JsonDocument.Parse(json);
        var response = DualHardwareResponseJson(
            "recovery-only-binding-boundary-rejected", true, "PairTransactionFound", new
            {
                transactionId = transactionId.ToString("N"),
                found = true,
                result = document.RootElement,
            }, DualHardwareCameraAgentProtocol.CaptureRecoveryOnlySchemaVersion);
        Check.ThrowsHardwareProtocol("InvalidPayload", () =>
            DualHardwareCameraAgentProtocolCodec.DeserializeCaptureRecoveryOnlyQueryResponse(
                response, "recovery-only-binding-boundary-rejected", transactionId));
    }
}

// Minimal CaptureRecoveryOnly terminal (Failed/CaptureCameraA, no originals) with
// a configurable evidence.bindingInvalidationReason: null omits the property
// entirely (missing-field case), any other value is written verbatim as a
// quoted JSON string.
static string BuildRecoveryOnlyTerminalJson(Guid transactionId, string? bindingInvalidationReasonToken) =>
    BuildRecoveryOnlyTerminalJsonRaw(
        transactionId,
        bindingInvalidationReasonToken is null ? null : $"\"{bindingInvalidationReasonToken}\"");

// Same shape, but the caller supplies the already-JSON-encoded binding reason
// value verbatim (e.g. "\"SdkError\"" or the bare token "null"), so a literal
// JSON null can be exercised too, not just a quoted string.
static string BuildRecoveryOnlyTerminalJsonRaw(Guid transactionId, string? rawBindingInvalidationReasonJson)
{
    var bindingSegment = rawBindingInvalidationReasonJson is null
        ? string.Empty
        : $"\"bindingInvalidationReason\":{rawBindingInvalidationReasonJson},";
    return "{" +
        $"\"transactionId\":\"{transactionId:N}\"," +
        "\"capturePurpose\":\"CaptureRecoveryOnly\"," +
        "\"stitchOutcome\":\"Pending\"," +
        "\"a0QualityApproval\":\"Unapproved\"," +
        "\"originals\":[]," +
        "\"terminalState\":\"Failed\"," +
        "\"failureCode\":\"CaptureCameraA\"," +
        "\"evidence\":{" +
            "\"terminalState\":\"Failed\"," +
            "\"identitySnapshot\":{\"status\":\"Ready\",\"reasonCode\":\"anonymous-test-ready\"," +
                "\"observedAtUtc\":\"2026-08-14T00:00:00+00:00\",\"expiresAtUtc\":\"2026-08-15T00:00:00+00:00\"}," +
            "\"captureProfileSchemaVersion\":\"a0.dual-capture-profile.operator-approved.v1\"," +
            "\"captureProfileApprovalBasis\":\"operator-approved-capture-recovery-only-v1\"," +
            "\"cameraModel\":\"Nikon D810\"," +
            "\"imageFormat\":\"JPEG Fine\"," +
            "\"imageSize\":\"L\"," +
            "\"pixelDimensions\":\"7360x4912\"," +
            bindingSegment +
            "\"watchdogStartedAtUtc\":\"2026-08-14T00:00:00+00:00\"," +
            "\"watchdogDeadlineUtc\":\"2026-08-14T00:03:00+00:00\"," +
            "\"completedAtUtc\":\"2026-08-14T00:01:00+00:00\"," +
            "\"watchdogCompletedInTime\":true," +
            "\"liveViewStopAndCloseConfirmed\":true," +
            "\"exactDeleteConfirmedForEveryRetainedOriginal\":true," +
            "\"bothSpoolsEmptyAfter\":true," +
            "\"automaticRetryCount\":0" +
        "}" +
    "}";
}

static string DualHardwareCapabilitiesResponseJson(
    string requestId,
    int automaticRetryCount = 0,
    bool supportsCaptureRecoveryOnly = false) =>
    DualHardwareResponseJson(requestId, true, "DualCapabilities", new
    {
        cameraMode = "DualCamera",
        protocolVersion = 2,
        orderedRequiredAliases = new[] { "CAM-A", "CAM-B" },
        supportedOperations = new[]
        {
            "get-dual-capabilities",
            "reserve-pair-transaction",
            "start-reserved-pair",
            supportsCaptureRecoveryOnly
                ? "start-reserved-capture-recovery-only"
                : null,
            "get-pair-transaction-result",
            "close-reserved-pair-transaction",
        }.Where(operation => operation is not null).ToArray(),
        pairJournalDurable = true,
        sameTransactionQueryOnly = true,
        automaticRetryCount,
    });

static string DualHardwareResponseJson(
    string requestId,
    bool success,
    string resultCode,
    object payload,
    string schemaVersion = DualHardwareCameraAgentProtocol.SchemaVersion) =>
    JsonSerializer.Serialize(new
    {
        schemaVersion,
        simulation = false,
        marker = DualHardwareCameraAgentProtocol.Marker,
        requestId,
        success,
        resultCode,
        payload,
    }, new JsonSerializerOptions
    {
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        Converters = { new JsonStringEnumConverter(), new TestTransactionIdConverter() },
    });

static async Task ContinuousHardwareLiveViewV2Async()
{
    var sessionId = new string('a', 32);
    var frame = new byte[] { 0xFF, 0xD8, 0xFF, 0xD9 };
    var frameHash = Convert.ToHexString(SHA256.HashData(frame)).ToLowerInvariant();
    var transport = new RecordingHardwareTransport(requestJson =>
    {
        using var request = JsonDocument.Parse(requestJson);
        var root = request.RootElement;
        var requestId = root.GetProperty("requestId").GetString()!;
        var operation = root.GetProperty("operation").GetString()!;
        var state = operation switch
        {
            "start-live-view" => "Started",
            "read-live-view-frame" => "Frame",
            "live-view-heartbeat" => "Heartbeat",
            "stop-live-view" => "Stopped",
            "close-agent-session" => "Closed",
            _ => throw new InvalidOperationException("unexpected v2 operation"),
        };
        var running = state is "Started" or "Frame" or "Heartbeat";
        return JsonSerializer.Serialize(new
        {
            schemaVersion = "a0.camera-agent.hardware.v2",
            simulation = false,
            marker = "Hardware",
            requestId,
            success = true,
            resultCode = state,
            payload = new
            {
                cameraMode = "SingleCamera",
                cameraAlias = "CAM-A",
                sessionId,
                state,
                frameNumber = state == "Frame" ? 1UL : 0UL,
                frameSize = state == "Frame" ? frame.Length : 0,
                frameSha256 = state == "Frame" ? frameHash : string.Empty,
                frameJpegBase64 = state == "Frame" ? Convert.ToBase64String(frame) : string.Empty,
                previewIsOriginal = false,
                previewIsStitchInput = false,
                sdkSessionOpen = running,
                liveViewRunning = running,
                heartbeatTimeoutSeconds = 20,
                maximumSessionSeconds = 600,
                realIdentifiersIncluded = false,
                errorCategory = string.Empty,
                errorDetail = string.Empty,
            },
        });
    });
    var client = new HardwareContinuousLiveViewClient(transport);
    Check.Equal("Started", (await client.StartAsync(sessionId)).Payload.State);
    var frameReply = await client.ReadFrameAsync(sessionId);
    Check.SequenceEqual(frame, frameReply.Payload.DecodeVerifiedFrame());
    Check.False(frameReply.Payload.PreviewIsOriginal, "Live View frame must never be an original.");
    Check.Equal("Stopped", (await client.StopAsync(sessionId)).Payload.State);
    Check.Equal("Closed", (await client.CloseAsync(sessionId)).Payload.State);
    Check.Equal(4, transport.RequestCount);

    await Check.ThrowsAsync<ArgumentException>(() => client.StartAsync("not-a-session"));

    foreach (var nonCanonicalBase64 in new[]
             {
                 Convert.ToBase64String(frame) + "\r\n",
                 Convert.ToBase64String(frame).Insert(4, " "),
                 Convert.ToBase64String(frame) + "=",
                 "/9j/2Q",
             })
    {
        var nonCanonical = frameReply.Payload with
        {
            FrameJpegBase64 = nonCanonicalBase64,
        };
        Check.Throws<HardwareProtocolViolationException>(
            () => nonCanonical.DecodeVerifiedFrame());
    }
}

static Task OperatorReadinessClassificationAsync()
{
    var today = new DateOnly(2026, 8, 7);
    var withoutAck = CreateReadySnapshot(safetyAcknowledged: false);
    Check.Equal(OperatorUiState.AwaitingSafetyAck, OperatorReadinessEvaluator.GetReadyState(withoutAck, today));
    Check.False(
        OperatorReadinessEvaluator.Evaluate(withoutAck, OperatorUiState.AwaitingSafetyAck, today, false, false).Capture.Allowed,
        "Capture must remain blocked before the startup-session acknowledgment.");

    var readyWithCorrection = CreateReadySnapshot(safetyAcknowledged: true);
    Check.Equal(OperatorUiState.ReadyWithCorrection, OperatorReadinessEvaluator.GetReadyState(readyWithCorrection, today));
    var notices = OperatorReadinessEvaluator.BuildNotices(readyWithCorrection, today);
    Check.True(notices.Any(notice => notice.Code == "AutomaticCorrectionPlanned"), "Planned correction must stay visible.");
    Check.True(notices.Any(notice => notice.Code == "PreviewIsNotOriginal"), "Preview provenance must stay visible.");
    Check.True(
        OperatorReadinessEvaluator.Evaluate(readyWithCorrection, OperatorUiState.ReadyWithCorrection, today, false, false).Capture.Allowed,
        "In-range correction must allow one-click capture without another dialog.");
    return Task.CompletedTask;
}

static Task OperatorReadinessBlockersAsync()
{
    var today = new DateOnly(2026, 8, 7);
    var snapshot = CreateReadySnapshot(safetyAcknowledged: true) with
    {
        Cameras =
        [
            new CameraReadiness("CAM-A", false, false, false, false),
            new CameraReadiness("CAM-B", true, false, false, false),
        ],
        Profile = new RigProfileReadiness("RIG-TEST", "1", today.AddDays(-1), false, false),
        Setup = new SetupAssessment(SetupAssessmentStatus.PhysicalAdjustmentRequired, "adjust", [], ["left"]),
        OutputDirectoryValid = false,
        HasActiveTransaction = true,
        CameraStateRequiresInspection = true,
    };
    var codes = OperatorReadinessEvaluator.BuildNotices(snapshot, today).Select(notice => notice.Code).ToHashSet(StringComparer.Ordinal);
    foreach (var code in new[] { "CameraMissing", "IdentityUnbound", "SettingsMismatch", "CardNotKnownEmpty", "ProfileInvalid", "PhysicalAdjustmentRequired", "OutputInvalid", "ActiveTransaction", "CameraInspectionRequired" })
    {
        Check.True(codes.Contains(code), $"Missing blocker code {code}.");
    }
    Check.Equal(OperatorUiState.NotReady, OperatorReadinessEvaluator.GetReadyState(snapshot, today));
    return Task.CompletedTask;
}

static Task OperatorActionAvailabilityAsync()
{
    var today = new DateOnly(2026, 8, 7);
    var active = CreateReadySnapshot(safetyAcknowledged: true) with { HasActiveTransaction = true };
    var availability = OperatorReadinessEvaluator.Evaluate(active, OperatorUiState.Capturing, today, true, true);
    Check.False(availability.Capture.Allowed, "Double capture must be blocked.");
    Check.False(availability.LiveView.Allowed, "Live View changes must be blocked during capture.");
    Check.False(availability.Export.Allowed, "Export must be blocked during capture.");
    Check.False(availability.Restitch.Allowed, "Restitch must be blocked during capture.");
    Check.False(availability.PrepareNewCapture.Allowed, "Readiness reset must be blocked during capture.");
    Check.False(availability.OpenMaintenance.Allowed, "Maintenance must be blocked during capture.");

    var review = CreateReadySnapshot(safetyAcknowledged: true);
    availability = OperatorReadinessEvaluator.Evaluate(review, OperatorUiState.Review, today, true, true);
    Check.True(availability.Export.Allowed, "A reviewed stitch result must be explicitly exportable.");
    Check.True(availability.Restitch.Allowed, "Two retained originals must allow a separate restitch job.");
    Check.True(availability.PrepareNewCapture.Allowed, "A completed outcome must allow read-only preparation.");
    return Task.CompletedTask;
}

static Task OperatorIntegrationSlotsStayBlockedAsync()
{
    var today = DateOnly.FromDateTime(DateTime.Today);
    var snapshots = new[]
    {
        CreateReadySnapshot(safetyAcknowledged: true),
        CreateReadySnapshot(safetyAcknowledged: false),
        CreateReadySnapshot(safetyAcknowledged: true) with { HasActiveTransaction = true },
    };
    var checkedStates = 0;
    foreach (var snapshot in snapshots)
    {
        foreach (var state in Enum.GetValues<OperatorUiState>())
        {
            foreach (var hasExportable in new[] { false, true })
            {
                foreach (var canRestitch in new[] { false, true })
                {
                    var availability = OperatorReadinessEvaluator.Evaluate(snapshot, state, today, hasExportable, canRestitch);
                    foreach (var (name, decision) in new[]
                    {
                        ("AutoAdjust", availability.AutoAdjust),
                        ("PositionStep", availability.PositionStep),
                        ("Recalibrate", availability.Recalibrate),
                    })
                    {
                        Check.False(decision.Allowed, $"{name} must stay blocked in state {state}: nothing behind it is wired in.");
                        Check.True(!string.IsNullOrWhiteSpace(decision.DisabledReason), $"{name} must give a reason in state {state}.");
                    }

                    checkedStates++;
                }
            }
        }
    }

    Check.True(checkedStates == snapshots.Length * Enum.GetValues<OperatorUiState>().Length * 4, "Every state must be walked.");

    // An action name the record does not know is blocked with a reason, and the three placeholders resolve to their own blocks.
    var lookup = OperatorReadinessEvaluator.Evaluate(snapshots[0], OperatorUiState.Ready, today, true, true);
    foreach (var unknown in new[] { "", "Unknown", "autoadjust", "AutoAdjust ", "Delete" })
    {
        var decision = lookup.For(unknown);
        Check.False(decision.Allowed, $"An unknown action name '{unknown}' must be blocked.");
        Check.True(!string.IsNullOrWhiteSpace(decision.DisabledReason), $"An unknown action name '{unknown}' must give a reason.");
    }

    Check.Equal(lookup.AutoAdjust, lookup.For("AutoAdjust"));
    Check.Equal(lookup.PositionStep, lookup.For("PositionStep"));
    Check.Equal(lookup.Recalibrate, lookup.For("Recalibrate"));

    // The reasons are the only words the placeholders show; none may promise an approval, call a result a pass,
    // or name a cause that has not been measured.
    var reasons = new[]
    {
        OperatorIntegrationSlots.AutoAdjustDisabledReason,
        OperatorIntegrationSlots.PositionStepDisabledReason,
        OperatorIntegrationSlots.RecalibrateDisabledReason,
        OperatorIntegrationSlots.UnverifiedBandReason,
        OperatorIntegrationSlots.LevelIndicatorReason,
        OperatorIntegrationSlots.SettingsDifferenceReason,
        OperatorIntegrationSlots.SeamLineDisabledReason,
        OperatorIntegrationSlots.SeamLineLiveStopped,
        OperatorIntegrationSlots.SeamLineWaitingForPicture,
    };
    var forbidden = new[] { "承認待ち", "合格", "原因は紙", "平らな紙", "紙を押さえ", "折り目", "置き方を変え", "作業の後", "human gate" };
    foreach (var reason in reasons)
    {
        Check.True(reason.Length is > 0 and <= 80, $"A reason must be short enough to read at a glance: '{reason}'.");
        foreach (var word in forbidden)
        {
            Check.True(!reason.Contains(word, StringComparison.Ordinal), $"A reason must not contain '{word}': '{reason}'.");
        }
    }

    return Task.CompletedTask;
}

static Task CapturePlanValidationAsync()
{
    Check.SequenceEqual(new[] { "CAM-A" }, CapturePlan.Single("CAM-A").RequiredCameraAliases);
    Check.SequenceEqual(new[] { "CAM-B" }, CapturePlan.Single("CAM-B").RequiredCameraAliases);
    Check.SequenceEqual(new[] { "CAM-A", "CAM-B" }, CapturePlan.Dual().RequiredCameraAliases);
    Check.Throws<ArgumentException>(() => CapturePlan.Single("CAM-C"));
    Check.Throws<ArgumentException>(() => new CapturePlan
    {
        OperatingMode = CameraOperatingMode.SingleCamera,
        RequiredCameraAliases = ["CAM-A", "CAM-B"],
    }.Validate());
    Check.Throws<ArgumentException>(() => new CapturePlan
    {
        OperatingMode = CameraOperatingMode.DualCamera,
        RequiredCameraAliases = ["CAM-B", "CAM-A"],
    }.Validate());
    return Task.CompletedTask;
}

static async Task DurableSingleCameraSuccessAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        var source = new DeterministicSimulatedCaptureSource();
        var coordinator = new DurableSimulatedCaptureCoordinator(root, source);
        await coordinator.InitializeAsync();

        var transactionA = Guid.NewGuid();
        var resultA = await coordinator.ExecuteAsync(transactionA, CapturePlan.Single("CAM-A"));
        Check.Equal(SimulatedTransactionState.Complete, resultA.State);
        Check.Equal(CameraOperatingMode.SingleCamera, resultA.OperatingMode);
        Check.SequenceEqual(new[] { "CAM-A" }, resultA.RequiredCameraAliases);
        Check.SequenceEqual(
            new[]
            {
                SimulatedTransactionState.Idle,
                SimulatedTransactionState.CaptureA,
                SimulatedTransactionState.PersistA,
                SimulatedTransactionState.Complete,
            },
            resultA.TransitionHistory);
        Check.SequenceEqual(new[] { "CAM-A" }, resultA.Originals.Select(original => original.Alias));

        var transactionB = Guid.NewGuid();
        var resultB = await coordinator.ExecuteAsync(transactionB, CapturePlan.Single("CAM-B"));
        Check.Equal(SimulatedTransactionState.Complete, resultB.State);
        Check.Equal(CameraOperatingMode.SingleCamera, resultB.OperatingMode);
        Check.SequenceEqual(new[] { "CAM-B" }, resultB.RequiredCameraAliases);
        Check.SequenceEqual(
            new[]
            {
                SimulatedTransactionState.Idle,
                SimulatedTransactionState.CaptureB,
                SimulatedTransactionState.PersistB,
                SimulatedTransactionState.Complete,
            },
            resultB.TransitionHistory);
        Check.SequenceEqual(new[] { "CAM-B" }, resultB.Originals.Select(original => original.Alias));

        Check.Equal(1, source.GetCaptureCount("CAM-A"));
        Check.Equal(1, source.GetCaptureCount("CAM-B"));
        Check.False(File.Exists(coordinator.GetOriginalPath(transactionA, "CAM-B")), "Single CAM-A must not invent CAM-B.");
        Check.False(File.Exists(coordinator.GetOriginalPath(transactionB, "CAM-A")), "Single CAM-B must not invent CAM-A.");

        var restarted = new DurableSimulatedCaptureCoordinator(root, new DeterministicSimulatedCaptureSource());
        Check.Equal(0, (await restarted.InitializeAsync()).Count);
        var loadedB = await restarted.LoadAsync(transactionB);
        Check.Equal(CameraOperatingMode.SingleCamera, loadedB.OperatingMode);
        Check.SequenceEqual(new[] { "CAM-B" }, loadedB.RequiredCameraAliases);
    });
}

static async Task SingleCameraFailureAndNoRetryAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        var source = new DeterministicSimulatedCaptureSource(failAlias: "CAM-B");
        var coordinator = new DurableSimulatedCaptureCoordinator(root, source);
        await coordinator.InitializeAsync();
        var transactionId = Guid.NewGuid();

        var result = await coordinator.ExecuteAsync(transactionId, CapturePlan.Single("CAM-B"));
        Check.Equal(SimulatedTransactionState.FailedPartial, result.State);
        Check.Equal(CameraOperatingMode.SingleCamera, result.OperatingMode);
        Check.SequenceEqual(new[] { "CAM-B" }, result.RequiredCameraAliases);
        Check.Equal(0, result.Originals.Count);
        Check.Equal(0, source.GetCaptureCount("CAM-A"));
        Check.Equal(1, source.GetCaptureCount("CAM-B"));
        Check.Equal(0, result.AutomaticRetryCount);

        await Check.ThrowsAsync<InvalidOperationException>(() =>
            coordinator.ExecuteAsync(transactionId, CapturePlan.Single("CAM-B")));
        Check.Equal(1, source.GetCaptureCount("CAM-B"));
    });
}

static async Task SingleCameraCrashRestartAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        var firstSource = new DeterministicSimulatedCaptureSource();
        var firstCoordinator = new DurableSimulatedCaptureCoordinator(root, firstSource);
        await firstCoordinator.InitializeAsync();
        var transactionId = Guid.NewGuid();

        await Check.ThrowsAsync<SimulatedProcessCrashException>(() =>
            firstCoordinator.ExecuteAsync(
                transactionId,
                CapturePlan.Single("CAM-B"),
                SimulatedCrashPoint.AfterPersistA));
        var interrupted = await firstCoordinator.LoadAsync(transactionId);
        Check.Equal(SimulatedTransactionState.PersistB, interrupted.State);
        Check.Equal(CameraOperatingMode.SingleCamera, interrupted.OperatingMode);
        Check.SequenceEqual(new[] { "CAM-B" }, interrupted.RequiredCameraAliases);
        Check.SequenceEqual(new[] { "CAM-B" }, interrupted.Originals.Select(original => original.Alias));

        var restartedSource = new DeterministicSimulatedCaptureSource();
        var restarted = new DurableSimulatedCaptureCoordinator(root, restartedSource);
        var recovered = await restarted.InitializeAsync();
        Check.Equal(1, recovered.Count);
        Check.Equal(SimulatedTransactionState.FailedPartial, recovered[0].State);
        Check.Equal(CameraOperatingMode.SingleCamera, recovered[0].OperatingMode);
        Check.SequenceEqual(new[] { "CAM-B" }, recovered[0].RequiredCameraAliases);
        Check.SequenceEqual(new[] { "CAM-B" }, recovered[0].Originals.Select(original => original.Alias));
        Check.Equal(0, restartedSource.GetCaptureCount("CAM-A"));
        Check.Equal(0, restartedSource.GetCaptureCount("CAM-B"));
    });
}

static async Task LegacyJournalMigratesAsDualAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        var transactionId = Guid.NewGuid();
        var transactionDirectory = Path.Combine(root, transactionId.ToString("N"));
        Directory.CreateDirectory(transactionDirectory);
        var journalPath = Path.Combine(transactionDirectory, "transaction.json");
        var legacyJournal = $$"""
        {
          "schemaVersion": "a0.simulated-transaction.v1",
          "simulation": true,
          "marker": "Simulated",
          "transactionId": "{{transactionId}}",
          "state": "PersistA",
          "transitionHistory": ["Idle", "CaptureA", "PersistA"],
          "originals": [],
          "automaticRetryCount": 0,
          "terminalReason": null,
          "updatedAtUtc": "2026-08-07T00:00:00+00:00"
        }
        """;
        await File.WriteAllTextAsync(journalPath, legacyJournal);

        var source = new DeterministicSimulatedCaptureSource();
        var coordinator = new DurableSimulatedCaptureCoordinator(root, source);
        var recovered = await coordinator.InitializeAsync();

        Check.Equal(1, recovered.Count);
        Check.Equal(SimulatedTransactionState.FailedPartial, recovered[0].State);
        Check.Equal(CameraOperatingMode.DualCamera, recovered[0].OperatingMode);
        Check.SequenceEqual(new[] { "CAM-A", "CAM-B" }, recovered[0].RequiredCameraAliases);
        Check.Equal("RestartDetectedIncompleteTransaction", recovered[0].TerminalReason);
        Check.Equal(0, source.GetCaptureCount("CAM-A"));
        Check.Equal(0, source.GetCaptureCount("CAM-B"));

        var migratedJson = await File.ReadAllTextAsync(journalPath);
        using var migratedDocument = JsonDocument.Parse(migratedJson);
        Check.Equal("DualCamera", migratedDocument.RootElement.GetProperty("operatingMode").GetString());
        Check.SequenceEqual(
            new[] { "CAM-A", "CAM-B" },
            migratedDocument.RootElement.GetProperty("requiredCameraAliases")
                .EnumerateArray()
                .Select(element => element.GetString()!));
    });
}

static Task SingleCameraReadinessAsync()
{
    var today = new DateOnly(2026, 8, 10);
    var snapshot = CreateReadySnapshot(safetyAcknowledged: true) with
    {
        CapturePlan = CapturePlan.Single("CAM-A"),
        Cameras =
        [
            new CameraReadiness("CAM-A", true, true, true, true),
            new CameraReadiness("CAM-B", false, false, false, false),
        ],
        Setup = new SetupAssessment(SetupAssessmentStatus.Ready, "single ready", [], []),
    };

    var notices = OperatorReadinessEvaluator.BuildNotices(snapshot, today);
    Check.False(notices.Any(notice => notice.Code == "CameraMissing"), "Inactive CAM-B must not block Single CAM-A.");
    Check.False(notices.Any(notice => notice.Code == "NoShutterSync"), "Single mode must not display a pair-only warning.");
    Check.True(notices.Any(notice => notice.Code == "SingleCameraOutput"), "Single output provenance must be visible.");
    Check.Equal(OperatorUiState.Ready, OperatorReadinessEvaluator.GetReadyState(snapshot, today));

    var availability = OperatorReadinessEvaluator.Evaluate(snapshot, OperatorUiState.Review, today, true, false);
    Check.True(availability.Export.Allowed, "A reviewed single original must be explicitly exportable.");
    Check.False(availability.Restitch.Allowed, "A single original must not enable restitch.");

    var missingSelected = snapshot with
    {
        Cameras =
        [
            new CameraReadiness("CAM-A", false, false, false, false),
            new CameraReadiness("CAM-B", true, true, true, true),
        ],
    };
    Check.True(
        OperatorReadinessEvaluator.BuildNotices(missingSelected, today).Any(notice => notice.Code == "CameraMissing"),
        "The selected Single camera must remain required.");

    var extraConnected = snapshot with
    {
        Cameras =
        [
            new CameraReadiness("CAM-A", true, true, true, true),
            new CameraReadiness("CAM-B", true, true, true, true),
        ],
    };
    var extraConnectedNotices = OperatorReadinessEvaluator.BuildNotices(extraConnected, today);
    Check.True(
        extraConnectedNotices.Any(notice => notice.Code == "UnexpectedCameraConnected"),
        "Single mode must block an additional connected D810 instead of silently ignoring it.");
    Check.Equal(OperatorUiState.NotReady, OperatorReadinessEvaluator.GetReadyState(extraConnected, today));
    return Task.CompletedTask;
}

static ReadinessSnapshot CreateReadySnapshot(bool safetyAcknowledged) => new()
{
    SafetyAcknowledged = safetyAcknowledged,
    CapturePlan = CapturePlan.Dual(),
    Cameras =
    [
        new CameraReadiness("CAM-A", true, true, true, true),
        new CameraReadiness("CAM-B", true, true, true, true),
    ],
    Profile = new RigProfileReadiness("RIG-TEST", "1", new DateOnly(2027, 1, 1), true, true),
    Setup = new SetupAssessment(SetupAssessmentStatus.ReadyWithCorrection, "within bounds", ["rotation -0.2"], []),
    OutputDirectory = "simulated-output",
    OutputDirectoryValid = true,
    HasActiveTransaction = false,
    CameraStateRequiresInspection = false,
    Notices = [],
};

static Task ProtocolSerializationAndRejectionAsync()
{
    var request = CameraAgentProtocolCodec.CreateRequest(
        CameraAgentProtocol.Operations.Status,
        "request-serialization");
    var json = CameraAgentProtocolCodec.SerializeRequest(request);
    var roundTrip = CameraAgentProtocolCodec.DeserializeRequest(json);

    Check.Equal(CameraAgentProtocol.SchemaVersion, roundTrip.SchemaVersion);
    Check.True(roundTrip.Simulation, "The request must remain marked as simulation.");
    Check.Equal(CameraAgentProtocol.Marker, roundTrip.Marker);

    var unknownVersion = json.Replace(
        CameraAgentProtocol.SchemaVersion,
        "a0.camera-agent.simulated.v999",
        StringComparison.Ordinal);
    Check.ThrowsProtocol("UnsupportedSchemaVersion", () =>
        CameraAgentProtocolCodec.DeserializeRequest(unknownVersion));

    var nonSimulation = json.Replace("\"simulation\":true", "\"simulation\":false", StringComparison.Ordinal);
    Check.ThrowsProtocol("SimulationRequired", () =>
        CameraAgentProtocolCodec.DeserializeRequest(nonSimulation));

    var wrongMarker = json.Replace(
        $"\"marker\":\"{CameraAgentProtocol.Marker}\"",
        "\"marker\":\"Hardware\"",
        StringComparison.Ordinal);
    Check.ThrowsProtocol("SimulationMarkerRequired", () =>
        CameraAgentProtocolCodec.DeserializeRequest(wrongMarker));

    var response = CameraAgentProtocolCodec.CreateSuccess(
        request.RequestId,
        "StatusReady",
        JsonSerializer.SerializeToElement(new { marker = CameraAgentProtocol.Marker }));
    var responseRoundTrip = CameraAgentProtocolCodec.DeserializeResponse(
        CameraAgentProtocolCodec.SerializeResponse(response));
    Check.True(responseRoundTrip.Simulation, "The response must remain marked as simulation.");
    Check.Equal(CameraAgentProtocol.Marker, responseRoundTrip.Marker);

    var responseJson = CameraAgentProtocolCodec.SerializeResponse(response);
    var unknownResponseVersion = responseJson.Replace(
        CameraAgentProtocol.SchemaVersion,
        "a0.camera-agent.simulated.v999",
        StringComparison.Ordinal);
    Check.ThrowsProtocol("UnsupportedSchemaVersion", () =>
        CameraAgentProtocolCodec.DeserializeResponse(unknownResponseVersion));

    var nonSimulationResponse = responseJson.Replace(
        "\"simulation\":true",
        "\"simulation\":false",
        StringComparison.Ordinal);
    Check.ThrowsProtocol("SimulationRequired", () =>
        CameraAgentProtocolCodec.DeserializeResponse(nonSimulationResponse));

    HardwareProtocolValidation();

    return Task.CompletedTask;
}

static void HardwareProtocolValidation()
{
    const string requestId = "hardware-contract";
    const string transactionId = "0123456789abcdef0123456789abcdef";
    const string runId = "run-1786300000000-1";
    var hash = new string('a', 64);
    var profileExpiry = new DateTimeOffset(2099, 8, 10, 0, 0, 0, TimeSpan.Zero);
    var profileSnapshot = new HardwareCaptureProfileSnapshot(
        "approved-single-cam-a",
        3,
        new string('b', 64),
        profileExpiry);

    var readinessRequest = HardwareCameraAgentProtocolCodec.CreateReadinessRequest("CAM-A", requestId);
    var readinessRequestJson = HardwareCameraAgentProtocolCodec.SerializeRequest(readinessRequest);
    var readinessRequestRoundTrip = HardwareCameraAgentProtocolCodec.DeserializeRequest(readinessRequestJson);
    Check.False(readinessRequestRoundTrip.Simulation, "Hardware requests must remain simulation=false.");
    Check.Equal(HardwareCameraAgentProtocol.Marker, readinessRequestRoundTrip.Marker);
    Check.Equal("CAM-A", readinessRequestRoundTrip.Payload.GetProperty("cameraAlias").GetString());
    Check.ThrowsProtocol("UnsupportedSchemaVersion", () =>
        CameraAgentProtocolCodec.DeserializeRequest(readinessRequestJson));

    Check.ThrowsHardwareProtocol("InvalidAlias", () =>
        HardwareCameraAgentProtocolCodec.CreateReadinessRequest("CAM-C"));
    Check.ThrowsHardwareProtocol("UnsupportedSchemaVersion", () =>
        HardwareCameraAgentProtocolCodec.DeserializeRequest(readinessRequestJson.Replace(
            HardwareCameraAgentProtocol.SchemaVersion,
            "a0.camera-agent.hardware.v999",
            StringComparison.Ordinal)));
    Check.ThrowsHardwareProtocol("HardwareProtocolRequired", () =>
        HardwareCameraAgentProtocolCodec.DeserializeRequest(readinessRequestJson.Replace(
            "\"simulation\":false",
            "\"simulation\":true",
            StringComparison.Ordinal)));
    Check.ThrowsHardwareProtocol("HardwareMarkerRequired", () =>
        HardwareCameraAgentProtocolCodec.DeserializeRequest(readinessRequestJson.Replace(
            "\"marker\":\"Hardware\"",
            "\"marker\":\"Simulated\"",
            StringComparison.Ordinal)));
    Check.ThrowsHardwareProtocol("UnsupportedOperation", () =>
        HardwareCameraAgentProtocolCodec.DeserializeRequest(readinessRequestJson.Replace(
            "\"operation\":\"get-single-readiness\"",
            "\"operation\":\"capture-pair\"",
            StringComparison.Ordinal)));
    Check.ThrowsHardwareProtocol("DuplicateField", () =>
        HardwareCameraAgentProtocolCodec.DeserializeRequest(readinessRequestJson.Replace(
            "\"requestId\":\"hardware-contract\"",
            "\"requestId\":\"hardware-contract\",\"requestId\":\"hardware-contract\"",
            StringComparison.Ordinal)));

    var requestWithUnknownRoot = readinessRequestJson.Insert(
        readinessRequestJson.Length - 1,
        ",\"unknown\":false");
    Check.ThrowsHardwareProtocol("MalformedEnvelope", () =>
        HardwareCameraAgentProtocolCodec.DeserializeRequest(requestWithUnknownRoot));

    var captureRequest = HardwareCameraAgentProtocolCodec.CreateCaptureRequest(
        transactionId,
        "CAM-A",
        profileSnapshot,
        HardwareCaptureSafetyConfirmations.AllConfirmed,
        liveViewHandoffRequested: false,
        requestId: "hardware-capture");
    var captureRequestJson = HardwareCameraAgentProtocolCodec.SerializeRequest(captureRequest);
    Check.True(
        captureRequestJson.Contains("\"exclusiveCameraControlConfirmed\":true", StringComparison.Ordinal) &&
        captureRequestJson.Contains("\"dedicatedSpoolScopeConfirmed\":true", StringComparison.Ordinal) &&
        captureRequestJson.Contains("\"exactObjectDeleteConfirmed\":true", StringComparison.Ordinal) &&
        captureRequestJson.Contains("\"expectedCaptureProfileId\":\"approved-single-cam-a\"", StringComparison.Ordinal) &&
        captureRequestJson.Contains("\"expectedCaptureProfileVersion\":3", StringComparison.Ordinal) &&
        captureRequestJson.Contains($"\"expectedCaptureProfileSha256\":\"{new string('b', 64)}\"", StringComparison.Ordinal) &&
        captureRequestJson.Contains("\"expectedCaptureProfileExpiresAtUtc\":\"2099-08-10T00:00:00Z\"", StringComparison.Ordinal),
        "Capture serialization must carry every safety confirmation and approved profile snapshot.");
    Check.ThrowsHardwareProtocol("CaptureProfileSnapshotRequired", () =>
        HardwareCameraAgentProtocolCodec.CreateCaptureRequest(
            transactionId,
            "CAM-A",
            HardwareCaptureSafetyConfirmations.AllConfirmed));
    Check.ThrowsHardwareProtocol("SafetyConfirmationRequired", () =>
        HardwareCameraAgentProtocolCodec.CreateCaptureRequest(
            transactionId,
            "CAM-A",
            profileSnapshot,
            new HardwareCaptureSafetyConfirmations(true, false, true),
            liveViewHandoffRequested: false));
    Check.ThrowsHardwareProtocol("InvalidTransactionId", () =>
        HardwareCameraAgentProtocolCodec.CreateCaptureRequest(
            "not-a-transaction",
            "CAM-A",
            profileSnapshot,
            HardwareCaptureSafetyConfirmations.AllConfirmed,
            liveViewHandoffRequested: false));
    // The Camera Agent accepts only lowercase transaction IDs at its entries, so
    // an uppercase or mixed-case ID is refused here before it is sent.
    foreach (var nonLowercaseId in new[]
    {
        "0123456789ABCDEF0123456789ABCDEF",
        "0123456789ABCDEF0123456789abcdef",
        "0123456789abcdef0123456789abcdeF",
    })
    {
        Check.ThrowsHardwareProtocol("InvalidTransactionId", () =>
            HardwareCameraAgentProtocolCodec.CreateCaptureRequest(
                nonLowercaseId,
                "CAM-A",
                profileSnapshot,
                HardwareCaptureSafetyConfirmations.AllConfirmed,
                liveViewHandoffRequested: false));
        Check.ThrowsHardwareProtocol("InvalidTransactionId", () =>
            HardwareCameraAgentProtocolCodec.SerializeRequest(
                HardwareCameraAgentProtocolCodec.CreateTransactionResultRequest(nonLowercaseId)));
    }
    Check.ThrowsHardwareProtocol("InvalidCaptureProfileSnapshot", () =>
        HardwareCameraAgentProtocolCodec.CreateCaptureRequest(
            transactionId,
            "CAM-A",
            profileSnapshot with { ExpiresAtUtc = profileExpiry.AddMilliseconds(1) },
            HardwareCaptureSafetyConfirmations.AllConfirmed,
            liveViewHandoffRequested: false));

    var captureWithNonCanonicalExpiry = captureRequestJson.Replace(
        "2099-08-10T00:00:00Z",
        "2099-08-10T00:00:00+00:00",
        StringComparison.Ordinal);
    Check.ThrowsHardwareProtocol("InvalidCaptureProfileSnapshot", () =>
        HardwareCameraAgentProtocolCodec.DeserializeRequest(captureWithNonCanonicalExpiry));
    Check.ThrowsHardwareProtocol("InvalidCaptureProfileSnapshot", () =>
        HardwareCameraAgentProtocolCodec.CreateCaptureRequest(
            transactionId,
            "CAM-A",
            profileSnapshot with
            {
                ExpiresAtUtc = new DateTimeOffset(2020, 1, 1, 0, 0, 0, TimeSpan.Zero),
            },
            HardwareCaptureSafetyConfirmations.AllConfirmed,
            liveViewHandoffRequested: false));

    var captureWithUnknownPayload = captureRequestJson.Replace(
        "\"liveViewHandoffRequested\":false}",
        "\"liveViewHandoffRequested\":false,\"unknown\":true}",
        StringComparison.Ordinal);
    Check.ThrowsHardwareProtocol("InvalidPayload", () =>
        HardwareCameraAgentProtocolCodec.DeserializeRequest(captureWithUnknownPayload));

    Check.ThrowsHardwareProtocol("SafetyConfirmationRequired", () =>
        HardwareCameraAgentProtocolCodec.CreateLiveViewProbeRequest(
            "CAM-A",
            new HardwareLiveViewSafetyConfirmation(false)));
    Check.ThrowsHardwareProtocol("InvalidLiveViewRequest", () =>
        HardwareCameraAgentProtocolCodec.CreateLiveViewProbeRequest(
            "CAM-A",
            HardwareLiveViewSafetyConfirmation.Confirmed,
            frames: 31));
    var liveViewRequest = HardwareCameraAgentProtocolCodec.CreateLiveViewProbeRequest(
        "CAM-B",
        HardwareLiveViewSafetyConfirmation.Confirmed,
        frames: 3,
        intervalMs: 25,
        requestId: "hardware-live-view");
    var liveViewRequestRoundTrip = HardwareCameraAgentProtocolCodec.DeserializeRequest(
        HardwareCameraAgentProtocolCodec.SerializeRequest(liveViewRequest));
    Check.Equal(3, liveViewRequestRoundTrip.Payload.GetProperty("liveViewFrames").GetInt32());
    Check.Equal(25, liveViewRequestRoundTrip.Payload.GetProperty("liveViewIntervalMs").GetInt32());

    var transactionRequest = HardwareCameraAgentProtocolCodec.CreateTransactionResultRequest(
        transactionId,
        "hardware-transaction-result");
    var transactionRequestRoundTrip = HardwareCameraAgentProtocolCodec.DeserializeRequest(
        HardwareCameraAgentProtocolCodec.SerializeRequest(transactionRequest));
    Check.Equal(HardwareCameraAgentProtocol.Operations.GetTransactionResult, transactionRequestRoundTrip.Operation);
    Check.Equal(transactionId, transactionRequestRoundTrip.Payload.GetProperty("transactionId").GetString());

    var ready = new HardwareSingleReadinessResult
    {
        CameraMode = "SingleCamera",
        CameraAlias = "CAM-A",
        Ready = true,
        SdkCameraCount = 1,
        WpdCameraCount = 1,
        SdkIdentityBound = true,
        WpdIdentityBound = true,
        SdkAliasMatches = true,
        WpdAliasMatches = true,
        SdkStatusProbed = true,
        SpoolInspected = true,
        SpoolPayloadObjectCount = 0,
        SpoolKnownEmpty = true,
        Firmware = "1.11",
        LiveViewStatus = "off",
        LiveViewStatusAvailable = true,
        CaptureProfileApproved = true,
        CaptureProfileId = "approved-single-cam-a",
        CaptureProfileVersion = 3,
        CaptureProfileSha256 = new string('b', 64),
        CaptureProfileCameraAlias = "CAM-A",
        CaptureProfileExpiresAtUtc = profileExpiry,
        CaptureProfileAliasMatches = true,
        SettingsMatchApprovedProfile = true,
        ObservedSettings = CreateObservedHardwareSettings(),
        ReadOnly = true,
        CaptureCommandSent = false,
        CameraObjectDeleteAttempted = false,
        CameraSettingsChanged = false,
        RealIdentifiersIncluded = false,
        FailureCategory = "",
        FailureDetail = "",
    };
    var readinessResponseJson = HardwareResponseJson(requestId, true, "SingleReady", ready);
    var readinessReply = HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
        readinessResponseJson,
        requestId,
        "CAM-A");
    Check.True(readinessReply.Payload.Ready, "Typed hardware readiness should accept complete one-camera evidence.");
    var forgedLiveViewOnReady = ready with { LiveViewStatus = "on" };
    Check.ThrowsHardwareProtocol("ForgedReadinessResult", () =>
        HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
            HardwareResponseJson(requestId, true, "SingleReady", forgedLiveViewOnReady),
            requestId,
            "CAM-A"));
    var liveViewOnNotReady = ready with
    {
        Ready = false,
        LiveViewStatus = "on",
        FailureCategory = "live_view_not_off",
        FailureDetail = "SDK Live View must be off before the WPD baseline.",
    };
    Check.False(HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
        HardwareResponseJson(requestId, true, "SingleNotReady", liveViewOnNotReady),
        requestId,
        "CAM-A").Payload.Ready, "Live View ON must remain a typed not-ready condition.");
    var liveViewUnknownNotReady = ready with
    {
        Ready = false,
        LiveViewStatus = "",
        LiveViewStatusAvailable = false,
        FailureCategory = "live_view_status_unavailable",
        FailureDetail = "SDK Live View status is unavailable.",
    };
    Check.False(HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
        HardwareResponseJson(requestId, true, "SingleNotReady", liveViewUnknownNotReady),
        requestId,
        "CAM-A").Payload.Ready, "Unavailable Live View status must remain a typed not-ready condition.");
    var extraCameraNotReady = ready with
    {
        Ready = false,
        SdkCameraCount = 2,
        WpdCameraCount = 2,
        SdkIdentityBound = false,
        WpdIdentityBound = false,
        SdkAliasMatches = false,
        WpdAliasMatches = false,
        SdkStatusProbed = false,
        SpoolInspected = false,
        SpoolKnownEmpty = false,
        FailureCategory = "camera_count_mismatch",
        FailureDetail = "single-camera operation requires exactly one body",
    };
    var extraCameraReply = HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
        HardwareResponseJson(requestId, true, "SingleNotReady", extraCameraNotReady),
        requestId,
        "CAM-A");
    Check.False(extraCameraReply.Payload.Ready, "A second connected body must remain an explicit hardware blocker.");
    Check.ThrowsProtocol("UnsupportedSchemaVersion", () =>
        CameraAgentProtocolCodec.DeserializeResponse(readinessResponseJson));
    Check.ThrowsHardwareProtocol("UnsupportedSchemaVersion", () =>
        HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
            readinessResponseJson.Replace(
                HardwareCameraAgentProtocol.SchemaVersion,
                "a0.camera-agent.hardware.v999",
                StringComparison.Ordinal),
            requestId,
            "CAM-A"));
    Check.ThrowsHardwareProtocol("MalformedEnvelope", () =>
        HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
            readinessResponseJson.Insert(readinessResponseJson.Length - 1, ",\"unknown\":true"),
            requestId,
            "CAM-A"));
    Check.ThrowsHardwareProtocol("InvalidPayload", () =>
        HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
            readinessResponseJson.Replace(
                "\"currentLabel\":null",
                "\"currentLabel\":null,\"unknownSettingField\":true",
                StringComparison.Ordinal),
            requestId,
            "CAM-A"));
    Check.ThrowsHardwareProtocol("InvalidAlias", () =>
        HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
            HardwareResponseJson(requestId, true, "SingleReady", ready with { CameraAlias = "CAM-C" }),
            requestId,
            "CAM-A"));
    Check.ThrowsHardwareProtocol("UnsafeReadinessResult", () =>
        HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
            HardwareResponseJson(requestId, true, "SingleReady", ready with { RealIdentifiersIncluded = true }),
            requestId,
            "CAM-A"));
    Check.ThrowsHardwareProtocol("ForgedReadinessResult", () =>
        HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
            HardwareResponseJson(requestId, true, "SingleReady", ready with { SdkCameraCount = 2 }),
            requestId,
            "CAM-A"));
    Check.ThrowsHardwareProtocol("ForgedReadinessResult", () =>
        HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
            HardwareResponseJson(
                requestId,
                true,
                "SingleReady",
                ready with
                {
                    CaptureProfileCameraAlias = "CAM-B",
                    CaptureProfileAliasMatches = false,
                    SettingsMatchApprovedProfile = false,
                }),
            requestId,
            "CAM-A"));
    Check.ThrowsHardwareProtocol("ForgedReadinessResult", () =>
        HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
            HardwareResponseJson(
                requestId,
                true,
                "SingleReady",
                ready with
                {
                    CaptureProfileExpiresAtUtc =
                        new DateTimeOffset(2020, 1, 1, 0, 0, 0, TimeSpan.Zero),
                }),
            requestId,
            "CAM-A"));
    var invalidProfileUtcJson = HardwareResponseJson(requestId, true, "SingleReady", ready)
        .Replace(
            "2099-08-10T00:00:00Z",
            "2099-08-10T00:00:00+00:00",
            StringComparison.Ordinal);
    Check.ThrowsHardwareProtocol("InvalidPayload", () =>
        HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
            invalidProfileUtcJson,
            requestId,
            "CAM-A"));
    Check.ThrowsHardwareProtocol("ForgedReadinessResult", () =>
        HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
            HardwareResponseJson(
                requestId,
                true,
                "SingleReady",
                ready with
                {
                    CaptureProfileApproved = false,
                    CaptureProfileId = "",
                    CaptureProfileVersion = 0,
                    CaptureProfileSha256 = "",
                    CaptureProfileCameraAlias = "",
                    CaptureProfileExpiresAtUtc = null,
                    CaptureProfileAliasMatches = false,
                    SettingsMatchApprovedProfile = false,
                }),
            requestId,
            "CAM-A"));
    Check.ThrowsHardwareProtocol("InvalidReadinessResult", () =>
        HardwareCameraAgentProtocolCodec.DeserializeReadinessResponse(
            HardwareResponseJson(
                requestId,
                true,
                "SingleReady",
                ready with
                {
                    ObservedSettings = ready.ObservedSettings with
                    {
                        CompressionLevel = ready.ObservedSettings.CompressionLevel with
                        {
                            Available = false,
                        },
                    },
                }),
            requestId,
            "CAM-A"));

    var original = new HardwareRetainedOriginalRecord
    {
        CameraAlias = "CAM-A",
        Path = @"C:\A0CameraStitcher\artifacts\run-1786300000000-1\hybrid-tx-1786300000001-1\CAM-A\original.jpg",
        SizeBytes = 4096,
        Sha256 = hash,
    };
    var capture = new HardwareSingleCaptureResult
    {
        CameraMode = "SingleCamera",
        CameraAlias = "CAM-A",
        RequiredCameraAlias = "CAM-A",
        RunId = runId,
        TransactionId = transactionId,
        CaptureProfileId = "approved-single-cam-a",
        CaptureProfileVersion = 3,
        CaptureProfileSha256 = new string('b', 64),
        CaptureProfileCameraAlias = "CAM-A",
        CaptureProfileExpiresAtUtc = profileExpiry,
        TerminalState = "Complete",
        ErrorCategory = "",
        ErrorDetail = "",
        RetainedOriginal = original,
        LiveViewHandoffRequested = false,
        LiveViewStoppedBeforeCapture = false,
        LiveViewSdkSessionClosedBeforeCapture = false,
        PostCaptureLiveViewProbeAttempted = false,
        PostCaptureLiveViewProbeSucceeded = false,
        PostCapturePreview = null,
        SpoolEmptyBeforeCapture = true,
        CameraObjectDeleteAttempted = true,
        CameraObjectDeleteSucceeded = true,
        SpoolEmptyAfterCleanup = true,
        AutomaticRetryCount = 0,
        TransactionWatchdogSeconds = 180,
        RealIdentifiersIncluded = false,
    };
    var captureResponseJson = HardwareResponseJson("capture-response", true, "CaptureComplete", capture);
    var captureReply = HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
        captureResponseJson,
        "capture-response",
        transactionId,
        "CAM-A",
        profileSnapshot,
        expectedLiveViewHandoffRequested: false);
    Check.Equal(original.Path, captureReply.Payload.RetainedOriginal?.Path);

    var historicalExpiry = new DateTimeOffset(2020, 1, 1, 0, 0, 0, TimeSpan.Zero);
    var historicalProfile = profileSnapshot with { ExpiresAtUtc = historicalExpiry };
    var historicalReply = HardwareCameraAgentProtocolCodec.DeserializeTransactionResultResponse(
        HardwareResponseJson(
            "historical-capture",
            true,
            "CaptureComplete",
            capture with { CaptureProfileExpiresAtUtc = historicalExpiry }),
        "historical-capture",
        transactionId,
        "CAM-A",
        historicalProfile,
        expectedLiveViewHandoffRequested: false);
    Check.Equal(
        "Complete",
        historicalReply.Payload.TerminalState);

    Check.ThrowsHardwareProtocol("CaptureProfileSnapshotMismatch", () =>
        HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
            HardwareResponseJson(
                "capture-response",
                true,
                "CaptureComplete",
                capture with { CaptureProfileSha256 = new string('c', 64) }),
            "capture-response",
            transactionId,
            "CAM-A",
            profileSnapshot,
            expectedLiveViewHandoffRequested: false));

    var profileSnapshotMismatch = capture with
    {
        CaptureProfileId = "replacement-single-cam-a",
        CaptureProfileVersion = 4,
        CaptureProfileSha256 = new string('c', 64),
        TerminalState = "Blocked",
        ErrorCategory = "capture_profile_snapshot_mismatch",
        ErrorDetail = "approved capture profile changed since readiness",
        RetainedOriginal = null,
        SpoolEmptyBeforeCapture = false,
        CameraObjectDeleteAttempted = false,
        CameraObjectDeleteSucceeded = false,
        SpoolEmptyAfterCleanup = false,
    };
    var mismatchReply = HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
        HardwareResponseJson(
            "capture-profile-mismatch",
            false,
            "capture_profile_snapshot_mismatch",
            profileSnapshotMismatch),
        "capture-profile-mismatch",
        transactionId,
        "CAM-A",
        profileSnapshot,
        expectedLiveViewHandoffRequested: false);
    Check.Equal("Blocked", mismatchReply.Payload.TerminalState);
    Check.ThrowsHardwareProtocol("ForgedCaptureProfileMismatch", () =>
        HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
            HardwareResponseJson(
                "forged-profile-mismatch",
                false,
                "capture_profile_snapshot_mismatch",
                profileSnapshotMismatch with
                {
                    CaptureProfileId = profileSnapshot.ProfileId,
                    CaptureProfileVersion = profileSnapshot.ProfileVersion,
                    CaptureProfileSha256 = profileSnapshot.Sha256,
                }),
            "forged-profile-mismatch",
            transactionId,
            "CAM-A",
            profileSnapshot,
            expectedLiveViewHandoffRequested: false));

    Check.ThrowsHardwareProtocol("InvalidVerifiedJpeg", () =>
        HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
            HardwareResponseJson(
                "capture-response",
                true,
                "CaptureComplete",
                capture with { RetainedOriginal = original with { Sha256 = hash.ToUpperInvariant() } }),
            "capture-response",
            transactionId,
            "CAM-A"));
    foreach (var invalidPath in new[]
             {
                 @"artifacts\CAM-A\original.jpg",
                 @"\\server\share\CAM-A\original.jpg",
                 @"C:\artifacts\..\outside\original.jpg",
             })
    {
        Check.ThrowsHardwareProtocol("InvalidArtifactPath", () =>
            HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
                HardwareResponseJson(
                    "capture-response",
                    true,
                    "CaptureComplete",
                    capture with { RetainedOriginal = original with { Path = invalidPath } }),
                "capture-response",
                transactionId,
                "CAM-A"));
    }

    Check.ThrowsHardwareProtocol("ForgedCaptureSuccess", () =>
        HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
            HardwareResponseJson(
                "capture-response",
                true,
                "CaptureComplete",
                capture with { CameraObjectDeleteSucceeded = false }),
            "capture-response",
            transactionId,
            "CAM-A"));
    Check.ThrowsHardwareProtocol("RequiredCameraAliasMismatch", () =>
        HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
            HardwareResponseJson(
                "capture-response",
                true,
                "CaptureComplete",
                capture with { RequiredCameraAlias = "CAM-B" }),
            "capture-response",
            transactionId,
            "CAM-A"));
    Check.ThrowsHardwareProtocol("RequestIdMismatch", () =>
        HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
            captureResponseJson,
            "different-request",
            transactionId,
            "CAM-A"));
    Check.ThrowsHardwareProtocol("TransactionIdMismatch", () =>
        HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
            captureResponseJson,
            "capture-response",
            "ffffffffffffffffffffffffffffffff",
            "CAM-A"));
    Check.ThrowsHardwareProtocol("InvalidTransactionId", () =>
        HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
            captureResponseJson,
            "capture-response",
            "0123456789ABCDEF0123456789ABCDEF",
            "CAM-A"));

    var inProgress = capture with
    {
        TerminalState = "InProgress",
        ErrorCategory = "transaction_in_progress",
        ErrorDetail = "query again without resubmitting capture",
        RetainedOriginal = null,
        SpoolEmptyBeforeCapture = false,
        CameraObjectDeleteAttempted = false,
        CameraObjectDeleteSucceeded = false,
        SpoolEmptyAfterCleanup = false,
    };
    var inProgressReply = HardwareCameraAgentProtocolCodec.DeserializeTransactionResultResponse(
        HardwareResponseJson("lookup-progress", false, "TransactionInProgress", inProgress),
        "lookup-progress",
        transactionId);
    Check.False(inProgressReply.Success, "An active transaction query must not masquerade as capture success.");
    Check.Equal("InProgress", inProgressReply.Payload.TerminalState);

    var reserved = inProgress with
    {
        TerminalState = "Reserved",
        ErrorCategory = "transaction_reserved",
        ErrorDetail = "transaction owner is active before camera access",
    };
    var reservedReply = HardwareCameraAgentProtocolCodec.DeserializeTransactionResultResponse(
        HardwareResponseJson("lookup-reserved", false, "TransactionReserved", reserved),
        "lookup-reserved",
        transactionId);
    Check.Equal("Reserved", reservedReply.Payload.TerminalState);

    var notFound = inProgress with
    {
        CameraAlias = "",
        RequiredCameraAlias = "",
        RunId = "",
        CaptureProfileId = "",
        CaptureProfileVersion = 0,
        CaptureProfileSha256 = "",
        CaptureProfileCameraAlias = "",
        CaptureProfileExpiresAtUtc = null,
        TerminalState = "Blocked",
        ErrorCategory = "transaction_not_found",
        ErrorDetail = "no durable transaction exists",
    };
    var notFoundReply = HardwareCameraAgentProtocolCodec.DeserializeTransactionResultResponse(
        HardwareResponseJson("lookup-missing", false, "TransactionNotFound", notFound),
        "lookup-missing",
        transactionId);
    Check.Equal("TransactionNotFound", notFoundReply.ResultCode);

    // #140: the Camera Agent also reports TransactionReserved for a lease-busy
    // race observed *before* the transaction journal is committed (no durable
    // record yet). That shape carries the same empty alias/runId as notFound
    // above (see tests/hardware_camera_agent_tests.cpp "reservation-directory
    // creation ... initial journal commit" case), unlike the `reserved` fixture
    // above which represents the post-commit shape with a populated alias.
    var reservedMissingRecord = notFound with
    {
        TerminalState = "Reserved",
        ErrorCategory = "transaction_reserved",
        ErrorDetail =
            "transaction owner is committing its initial durable reservation; query again without resubmitting capture",
    };
    var reservedMissingRecordReply = HardwareCameraAgentProtocolCodec.DeserializeTransactionResultResponse(
        HardwareResponseJson(
            "lookup-reserved-missing-record",
            false,
            "TransactionReserved",
            reservedMissingRecord),
        "lookup-reserved-missing-record",
        transactionId);
    Check.Equal("Reserved", reservedMissingRecordReply.Payload.TerminalState);
    Check.Equal("", reservedMissingRecordReply.Payload.CameraAlias);
    Check.Equal("", reservedMissingRecordReply.Payload.RunId);

    var incompleteReservation = notFound with
    {
        TerminalState = "FailedPartial",
        ErrorCategory = "transaction_reservation_incomplete",
        ErrorDetail = "reserved transaction has no committed journal",
    };
    var incompleteReply = HardwareCameraAgentProtocolCodec.DeserializeTransactionResultResponse(
        HardwareResponseJson(
            "lookup-incomplete",
            false,
            "transaction_reservation_incomplete",
            incompleteReservation),
        "lookup-incomplete",
        transactionId,
        "CAM-A",
        profileSnapshot,
        expectedLiveViewHandoffRequested: true);
    Check.Equal("FailedPartial", incompleteReply.Payload.TerminalState);

    // #149: transaction_journal_invalid is reported when the durable journal
    // itself could not be inspected, read, or parsed (missing/corrupt/reparse
    // point), so - like transaction_reservation_incomplete above - no
    // camera_alias/run_id can be attributed to the lookup. Before this fix the
    // response fell to the generic missingRecord check with an unrecognized
    // resultCode, so ValidateAlias("") rejected it as InvalidAlias instead of
    // surfacing the real journal-invalid diagnostic.
    var journalInvalid = notFound with
    {
        TerminalState = "FailedPartial",
        ErrorCategory = "transaction_journal_invalid",
        ErrorDetail = "durable Camera Agent transaction state is invalid",
    };
    var journalInvalidReply = HardwareCameraAgentProtocolCodec.DeserializeTransactionResultResponse(
        HardwareResponseJson(
            "lookup-journal-invalid",
            false,
            "transaction_journal_invalid",
            journalInvalid),
        "lookup-journal-invalid",
        transactionId);
    Check.Equal("FailedPartial", journalInvalidReply.Payload.TerminalState);
    Check.Equal("transaction_journal_invalid", journalInvalidReply.Payload.ErrorCategory);
    Check.Equal("", journalInvalidReply.Payload.CameraAlias);
    Check.Equal("", journalInvalidReply.Payload.RunId);

    Check.ThrowsHardwareProtocol("InvalidTransactionResult", () =>
        HardwareCameraAgentProtocolCodec.DeserializeTransactionResultResponse(
            HardwareResponseJson(
                "lookup-journal-invalid-wrong-state",
                false,
                "transaction_journal_invalid",
                journalInvalid with { TerminalState = "Blocked" }),
            "lookup-journal-invalid-wrong-state",
            transactionId));

    // #149 (populated-alias shape): a second reparse of an already-committed
    // Reserved/InProgress journal can also fail (see
    // tests/hardware_camera_agent_tests.cpp "populated-alias shape" case),
    // which keeps the camera_alias/run_id already learned from the first
    // successful read. Unlike journalInvalid above, this shape must NOT be
    // treated as missingRecord (only the alias/runId-empty shape is) and must
    // pass the dedicated transaction_journal_invalid switch case as a normal
    // populated response instead.
    var journalInvalidPopulated = inProgress with
    {
        TerminalState = "FailedPartial",
        ErrorCategory = "transaction_journal_invalid",
        ErrorDetail = "durable Camera Agent transaction state is invalid",
    };
    var journalInvalidPopulatedReply = HardwareCameraAgentProtocolCodec.DeserializeTransactionResultResponse(
        HardwareResponseJson(
            "lookup-journal-invalid-populated",
            false,
            "transaction_journal_invalid",
            journalInvalidPopulated),
        "lookup-journal-invalid-populated",
        transactionId);
    Check.Equal("FailedPartial", journalInvalidPopulatedReply.Payload.TerminalState);
    Check.Equal("CAM-A", journalInvalidPopulatedReply.Payload.CameraAlias);
    Check.False(
        string.IsNullOrEmpty(journalInvalidPopulatedReply.Payload.RunId),
        "the populated-alias shape must keep the run ID already learned on the first read.");

    Check.ThrowsHardwareProtocol("CameraAliasMismatch", () =>
        HardwareCameraAgentProtocolCodec.DeserializeTransactionResultResponse(
            HardwareResponseJson(
                "lookup-wrong-alias",
                false,
                "TransactionInProgress",
                inProgress with
                {
                    CameraAlias = "CAM-B",
                    RequiredCameraAlias = "CAM-B",
                    CaptureProfileCameraAlias = "CAM-B",
                }),
            "lookup-wrong-alias",
            transactionId,
            "CAM-A",
            profileSnapshot,
            expectedLiveViewHandoffRequested: false));

    Check.ThrowsHardwareProtocol("CaptureProfileCameraAliasMismatch", () =>
        HardwareCameraAgentProtocolCodec.DeserializeTransactionResultResponse(
            HardwareResponseJson(
                "lookup-wrong-profile-alias",
                false,
                "TransactionInProgress",
                inProgress with { CaptureProfileCameraAlias = "CAM-B" }),
            "lookup-wrong-profile-alias",
            transactionId,
            "CAM-A",
            profileSnapshot,
            expectedLiveViewHandoffRequested: false));

    var preview = new HardwarePreviewJpegRecord
    {
        Path = @"C:\A0CameraStitcher\artifacts\run-1786300000000-1\live-view\CAM-A\preview.jpg",
        SizeBytes = 2048,
        Sha256 = hash,
    };
    var handoffCapture = capture with
    {
        LiveViewHandoffRequested = true,
        LiveViewStoppedBeforeCapture = true,
        LiveViewSdkSessionClosedBeforeCapture = true,
        PostCaptureLiveViewProbeAttempted = true,
        PostCaptureLiveViewProbeSucceeded = true,
        PostCapturePreview = preview,
    };
    var handoffReply = HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
        HardwareResponseJson("handoff-capture", true, "CaptureComplete", handoffCapture),
        "handoff-capture",
        transactionId,
        "CAM-A",
        profileSnapshot,
        expectedLiveViewHandoffRequested: true);
    Check.True(
        handoffReply.Payload.PostCaptureLiveViewProbeSucceeded,
        "Successful handoff must prove a finite post-capture probe, not a continuing stream.");
    Check.ThrowsHardwareProtocol("LiveViewHandoffMismatch", () =>
        HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
            HardwareResponseJson("handoff-mismatch", true, "CaptureComplete", handoffCapture),
            "handoff-mismatch",
            transactionId,
            "CAM-A",
            profileSnapshot,
            expectedLiveViewHandoffRequested: false));

    var failedPostCaptureProbe = handoffCapture with
    {
        TerminalState = "FailedPartial",
        ErrorCategory = "post_capture_live_view_probe_failed",
        ErrorDetail = "finite post-capture Live View probe failed closed",
        PostCaptureLiveViewProbeSucceeded = false,
        PostCapturePreview = null,
    };
    var failedPostProbeReply = HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
        HardwareResponseJson(
            "handoff-post-probe-failed",
            false,
            "post_capture_live_view_probe_failed",
            failedPostCaptureProbe),
        "handoff-post-probe-failed",
        transactionId,
        "CAM-A",
        profileSnapshot,
        expectedLiveViewHandoffRequested: true);
    Check.Equal("FailedPartial", failedPostProbeReply.Payload.TerminalState);

    var liveView = new HardwareSingleLiveViewResult
    {
        CameraMode = "SingleCamera",
        CameraAlias = "CAM-A",
        RunId = runId,
        Frames = 3,
        LastFrameBytes = preview.SizeBytes,
        LastFrameSha256 = preview.Sha256,
        DurationMs = 240,
        PreviewPersisted = true,
        Preview = preview,
        PreviewIsOriginal = false,
        PreviewIsStitchInput = false,
        LiveViewStopped = true,
        SdkSessionClosed = true,
        RealIdentifiersIncluded = false,
        ErrorCategory = "",
        ErrorDetail = "",
    };
    var liveViewReply = HardwareCameraAgentProtocolCodec.DeserializeLiveViewResponse(
        HardwareResponseJson("live-view-response", true, "LiveViewProbeComplete", liveView),
        "live-view-response",
        "CAM-A",
        expectedFrames: 3);
    Check.False(liveViewReply.Payload.PreviewIsOriginal, "Preview provenance must remain non-original.");
    var previewPersistenceFailure = liveView with
    {
        PreviewPersisted = false,
        Preview = null,
        ErrorCategory = "live_view_exception",
        ErrorDetail = "verified preview persistence failed closed",
    };
    var previewFailureReply = HardwareCameraAgentProtocolCodec.DeserializeLiveViewResponse(
        HardwareResponseJson(
            "live-view-preview-failure",
            false,
            "live_view_exception",
            previewPersistenceFailure),
        "live-view-preview-failure",
        "CAM-A",
        expectedFrames: 3);
    Check.False(
        previewFailureReply.Success,
        "A failed preview persistence may retain frame hash and closed-session evidence without claiming success.");
    Check.ThrowsHardwareProtocol("ForgedLiveViewSuccess", () =>
        HardwareCameraAgentProtocolCodec.DeserializeLiveViewResponse(
            HardwareResponseJson("live-view-response", true, "LiveViewProbeComplete", liveView),
            "live-view-response",
            "CAM-A",
            expectedFrames: 2));
    Check.ThrowsHardwareProtocol("InvalidVerifiedJpeg", () =>
        HardwareCameraAgentProtocolCodec.DeserializeLiveViewResponse(
            HardwareResponseJson(
                "live-view-response",
                true,
                "LiveViewProbeComplete",
                liveView with { Preview = preview with { Sha256 = new string('F', 64) } }),
            "live-view-response",
            "CAM-A",
            expectedFrames: 3));
    Check.ThrowsHardwareProtocol("UnsafeLiveViewResult", () =>
        HardwareCameraAgentProtocolCodec.DeserializeLiveViewResponse(
            HardwareResponseJson(
                "live-view-response",
                true,
                "LiveViewProbeComplete",
                liveView with { PreviewIsOriginal = true }),
            "live-view-response",
            "CAM-A",
            expectedFrames: 3));
    Check.ThrowsHardwareProtocol("ForgedLiveViewSuccess", () =>
        HardwareCameraAgentProtocolCodec.DeserializeLiveViewResponse(
            HardwareResponseJson(
                "live-view-response",
                true,
                "LiveViewProbeComplete",
                liveView with { SdkSessionClosed = false }),
            "live-view-response",
            "CAM-A",
            expectedFrames: 3));

    var remoteFailure = new HardwareCameraAgentFailure
    {
        CameraAccess = "None",
        RejectionCode = "SafetyConfirmationRequired",
        ErrorDetail = "all capture confirmations are required",
        RealIdentifiersIncluded = false,
    };
    try
    {
        HardwareCameraAgentProtocolCodec.DeserializeCaptureResponse(
            HardwareResponseJson("capture-rejected", false, "ProtocolRejected", remoteFailure),
            "capture-rejected",
            transactionId,
            "CAM-A");
        throw new InvalidOperationException("A protocol rejection must surface as a typed remote exception.");
    }
    catch (HardwareCameraAgentRemoteException exception)
    {
        Check.Equal("ProtocolRejected", exception.ResultCode);
        Check.Equal("SafetyConfirmationRequired", exception.RejectionCode);
    }
}

static string HardwareResponseJson<T>(
    string requestId,
    bool success,
    string resultCode,
    T payload) =>
    JsonSerializer.Serialize(
        new
        {
            schemaVersion = HardwareCameraAgentProtocol.SchemaVersion,
            simulation = false,
            marker = HardwareCameraAgentProtocol.Marker,
            requestId,
            success,
            resultCode,
            payload,
        },
        new JsonSerializerOptions { PropertyNamingPolicy = JsonNamingPolicy.CamelCase });

static HardwareObservedCameraSettings CreateObservedHardwareSettings() => new()
{
    FileType = new HardwareObservedCameraSetting
    {
        Available = false,
        CapType = "unsupported",
        ProbeState = "not-advertised",
        ValueType = "unsupported",
        CurrentValue = null,
        CurrentIndex = null,
        CurrentLabel = null,
    },
    CompressionLevel = ObservedLabelSetting("JPEG Fine", 2),
    ImageSize = ObservedLabelSetting("L(7360*4912)", 0),
    ExposureMode = ObservedNumericSetting(3, 3),
    ShutterSpeed = ObservedLabelSetting("1/6", 26),
    Aperture = ObservedLabelSetting("8", 9),
    Sensitivity = ObservedLabelSetting("64", 3),
    WhiteBalanceMode = ObservedLabelSetting("Preset 1", 7),
    FocusMode = ObservedNumericSetting(1, null),
};

static HardwareObservedCameraSetting ObservedLabelSetting(string label, uint index) => new()
{
    Available = true,
    CapType = "enum",
    ProbeState = "available",
    ValueType = "packed-string",
    CurrentValue = null,
    CurrentIndex = index,
    CurrentLabel = label,
};

static HardwareObservedCameraSetting ObservedNumericSetting(uint value, uint? index) => new()
{
    Available = true,
    CapType = "unsigned",
    ProbeState = "available",
    ValueType = "unsigned",
    CurrentValue = value,
    CurrentIndex = index,
    CurrentLabel = null,
};

static async Task HardwareNamedPipeRoundtripAsync()
{
    var pipeName = $"a0-camera-stitcher-hardware-{Guid.NewGuid():N}";
    var serverTask = ServeHardwareReadinessOnceAsync(pipeName);
    // The fake server above runs in this same test process, so its actual named pipe server PID
    // is this process's own PID.
    var client = new HardwareCameraAgentClient(
        pipeName,
        Environment.ProcessId,
        connectTimeout: TestWaits.Ceiling,
        responseTimeout: TestWaits.Ceiling);

    var reply = await client.GetSingleReadinessAsync("CAM-B");
    Check.True(reply.Success && reply.Payload.Ready, "The typed hardware client must accept a valid local pipe response.");
    Check.Equal("CAM-B", reply.Payload.CameraAlias);
    await serverTask;

    await HardwareInvalidResponseDoesNotReceiveAcknowledgmentAsync();
    await HardwareConnectFailureIsTypedAsync();
    await HardwarePostDispatchCancellationIsNotConnectFailureAsync();
    await HardwareServerIdentityMismatchFailsClosedAsync();
}

static async Task HardwareConnectFailureIsTypedAsync()
{
    var pipeName = $"a0-camera-stitcher-hardware-missing-{Guid.NewGuid():N}";
    // No server exists for this pipe name, so ConnectAsync itself must fail before the Issue #85
    // identity check ever runs -- server-identity verification is intentionally not exercised
    // here.
    var transport = NamedPipeHardwareCameraAgentTransport.CreateWithoutServerIdentityVerificationForTesting(
        pipeName,
        connectTimeout: TestWaits.Ceiling,
        responseTimeout: TestWaits.Ceiling);
    using var cancellationSource = new CancellationTokenSource();
    cancellationSource.Cancel();

    try
    {
        await transport.SendAsync("{}", cancellationSource.Token);
        throw new InvalidOperationException("A cancelled pre-dispatch connection must fail.");
    }
    catch (HardwareCameraAgentConnectException exception)
    {
        Check.Equal(pipeName, exception.PipeName);
        Check.True(
            exception.CallerCancellationRequested,
            "The typed connect failure must preserve caller-cancellation context.");
        Check.True(
            exception.InnerException is OperationCanceledException,
            "The typed connect failure must preserve its transport cause.");
    }
}

static async Task HardwarePostDispatchCancellationIsNotConnectFailureAsync()
{
    var pipeName = $"a0-camera-stitcher-hardware-dispatched-{Guid.NewGuid():N}";
    var requestReceived = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
    var releaseServer = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
    var serverTask = HoldHardwarePipeAfterRequestAsync(
        pipeName,
        requestReceived,
        releaseServer);
    // The fake server above runs in this same test process, so its actual named pipe server PID
    // is this process's own PID -- this exercises the Issue #85 identity check on its normal
    // (matching) path as a side effect of dispatch actually happening.
    var transport = new NamedPipeHardwareCameraAgentTransport(
        pipeName,
        Environment.ProcessId,
        connectTimeout: TestWaits.Ceiling,
        responseTimeout: TestWaits.Ceiling);
    using var cancellationSource = new CancellationTokenSource();
    var responseTask = transport.SendAsync("{}", cancellationSource.Token);

    await requestReceived.Task.AwaitAsync();
    cancellationSource.Cancel();
    try
    {
        await responseTask;
        throw new InvalidOperationException("A cancelled dispatched request must fail.");
    }
    catch (HardwareCameraAgentConnectException)
    {
        throw new InvalidOperationException(
            "A post-dispatch cancellation must never authorize connect-failure cleanup.");
    }
    catch (OperationCanceledException)
    {
        // Expected: only pre-dispatch connection failures receive the lifecycle-safe wrapper.
    }
    finally
    {
        releaseServer.TrySetResult(true);
        await serverTask;
    }
}

// GitHub Issue #85: the client must reject a connection whose actual named pipe server process
// does not match the process it expected, and it must do so before ever writing a request frame.
static async Task HardwareServerIdentityMismatchFailsClosedAsync()
{
    var pipeName = $"a0-camera-stitcher-hardware-identity-{Guid.NewGuid():N}";
    var clientDone = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
    var serverTask = ServeHardwareConnectionOnlyOnceAsync(pipeName, clientDone.Task);

    // Deliberately wrong: the fake server above always answers from this very test process, so
    // any PID other than Environment.ProcessId is guaranteed to mismatch it.
    var wrongServerProcessId = Environment.ProcessId == int.MaxValue
        ? Environment.ProcessId - 1
        : Environment.ProcessId + 1;
    var transport = new NamedPipeHardwareCameraAgentTransport(
        pipeName,
        wrongServerProcessId,
        connectTimeout: TestWaits.Ceiling,
        responseTimeout: TestWaits.Ceiling);

    try
    {
        try
        {
            await transport.SendAsync("{}");
            throw new InvalidOperationException("A server-identity mismatch must fail closed before dispatch.");
        }
        catch (HardwareCameraAgentServerIdentityException exception)
        {
            Check.Equal(pipeName, exception.PipeName);
            Check.Equal(wrongServerProcessId, exception.ExpectedServerProcessId);
            Check.Equal(Environment.ProcessId, exception.ActualServerProcessId);
            Check.False(
                exception.CallerCancellationRequested,
                "A server-identity mismatch is not a caller cancellation.");
        }
    }
    finally
    {
        clientDone.TrySetResult(true);
        await serverTask;
    }
}

static async Task ServeHardwareConnectionOnlyOnceAsync(string pipeName, Task clientDone)
{
    await using var pipe = new NamedPipeServerStream(
        pipeName,
        PipeDirection.InOut,
        maxNumberOfServerInstances: 1,
        PipeTransmissionMode.Byte,
        PipeOptions.Asynchronous);
    using var timeoutSource = new CancellationTokenSource(TestWaits.Ceiling);
    await pipe.WaitForConnectionAsync(timeoutSource.Token);
    // The client is expected to fail its own server-identity check and never write a request
    // frame. Keep the pipe open only until the client signals its check is done, so the
    // client-side GetNamedPipeServerProcessId call always sees a live server handle.
    await clientDone.WaitAsync(timeoutSource.Token);
}

static async Task HoldHardwarePipeAfterRequestAsync(
    string pipeName,
    TaskCompletionSource<bool> requestReceived,
    TaskCompletionSource<bool> releaseServer)
{
    await using var pipe = new NamedPipeServerStream(
        pipeName,
        PipeDirection.InOut,
        maxNumberOfServerInstances: 1,
        PipeTransmissionMode.Byte,
        PipeOptions.Asynchronous);
    using var timeoutSource = new CancellationTokenSource(TestWaits.Ceiling);
    await pipe.WaitForConnectionAsync(timeoutSource.Token);
    _ = await ReadTestPipeFrameAsync(pipe, timeoutSource.Token);
    requestReceived.TrySetResult(true);
    await releaseServer.Task.WaitAsync(timeoutSource.Token);
}

static async Task ServeHardwareReadinessOnceAsync(string pipeName)
{
    await using var pipe = new NamedPipeServerStream(
        pipeName,
        PipeDirection.InOut,
        maxNumberOfServerInstances: 1,
        PipeTransmissionMode.Byte,
        PipeOptions.Asynchronous);
    using var timeoutSource = new CancellationTokenSource(TestWaits.Ceiling);
    await pipe.WaitForConnectionAsync(timeoutSource.Token);
    var requestJson = await ReadTestPipeFrameAsync(pipe, timeoutSource.Token);
    var request = HardwareCameraAgentProtocolCodec.DeserializeRequest(requestJson);
    Check.Equal(HardwareCameraAgentProtocol.Operations.GetSingleReadiness, request.Operation);
    Check.Equal("CAM-B", request.Payload.GetProperty("cameraAlias").GetString());

    var ready = new HardwareSingleReadinessResult
    {
        CameraMode = "SingleCamera",
        CameraAlias = "CAM-B",
        Ready = true,
        SdkCameraCount = 1,
        WpdCameraCount = 1,
        SdkIdentityBound = true,
        WpdIdentityBound = true,
        SdkAliasMatches = true,
        WpdAliasMatches = true,
        SdkStatusProbed = true,
        SpoolInspected = true,
        SpoolPayloadObjectCount = 0,
        SpoolKnownEmpty = true,
        Firmware = "1.11",
        LiveViewStatus = "off",
        LiveViewStatusAvailable = true,
        CaptureProfileApproved = true,
        CaptureProfileId = "approved-single-cam-b",
        CaptureProfileVersion = 5,
        CaptureProfileSha256 = new string('c', 64),
        CaptureProfileCameraAlias = "CAM-B",
        CaptureProfileExpiresAtUtc = new DateTimeOffset(2099, 8, 10, 0, 0, 0, TimeSpan.Zero),
        CaptureProfileAliasMatches = true,
        SettingsMatchApprovedProfile = true,
        ObservedSettings = CreateObservedHardwareSettings(),
        ReadOnly = true,
        CaptureCommandSent = false,
        CameraObjectDeleteAttempted = false,
        CameraSettingsChanged = false,
        RealIdentifiersIncluded = false,
        FailureCategory = "",
        FailureDetail = "",
    };
    await WriteTestPipeFrameAsync(
        pipe,
        HardwareResponseJson(request.RequestId, true, "SingleReady", ready),
        timeoutSource.Token);
    var acknowledgment = new byte[1];
    await ReadTestPipeExactlyAsync(pipe, acknowledgment, timeoutSource.Token);
    Check.Equal((byte)0x06, acknowledgment[0]);
}

static async Task HardwareInvalidResponseDoesNotReceiveAcknowledgmentAsync()
{
    foreach (var invalidUtf8 in new[] { false, true })
    {
        var pipeName = $"a0-camera-stitcher-hardware-invalid-{Guid.NewGuid():N}";
        var serverTask = ServeInvalidHardwareResponseOnceAsync(pipeName, invalidUtf8);
        // The fake server above runs in this same test process, so its actual named pipe server
        // PID is this process's own PID.
        var transport = new NamedPipeHardwareCameraAgentTransport(
            pipeName,
            Environment.ProcessId,
            connectTimeout: TestWaits.Ceiling,
            responseTimeout: TestWaits.Ceiling);
        await Check.ThrowsAsync<IOException>(() => transport.SendAsync("{}"));
        Check.False(await serverTask, "An invalid response frame must not receive a delivery acknowledgment.");
    }
}

static async Task<bool> ServeInvalidHardwareResponseOnceAsync(string pipeName, bool invalidUtf8)
{
    await using var pipe = new NamedPipeServerStream(
        pipeName,
        PipeDirection.InOut,
        maxNumberOfServerInstances: 1,
        PipeTransmissionMode.Byte,
        PipeOptions.Asynchronous);
    using var timeoutSource = new CancellationTokenSource(TestWaits.Ceiling);
    await pipe.WaitForConnectionAsync(timeoutSource.Token);
    _ = await ReadTestPipeFrameAsync(pipe, timeoutSource.Token);
    var header = new byte[sizeof(int)];
    BinaryPrimitives.WriteInt32LittleEndian(header, invalidUtf8 ? 1 : 1024 * 1024 + 1);
    await pipe.WriteAsync(header, timeoutSource.Token);
    if (invalidUtf8)
    {
        await pipe.WriteAsync(new byte[] { 0xff }, timeoutSource.Token);
    }
    await pipe.FlushAsync(timeoutSource.Token);
    try
    {
        var acknowledgment = new byte[1];
        return await pipe.ReadAsync(acknowledgment, timeoutSource.Token) == 1;
    }
    catch (IOException)
    {
        return false;
    }
}

static async Task<string> ReadTestPipeFrameAsync(Stream stream, CancellationToken cancellationToken)
{
    var header = new byte[sizeof(int)];
    await ReadTestPipeExactlyAsync(stream, header, cancellationToken);
    var length = BinaryPrimitives.ReadInt32LittleEndian(header);
    Check.True(length is > 0 and <= 1024 * 1024, "The hardware test pipe frame length is invalid.");
    var payload = new byte[length];
    await ReadTestPipeExactlyAsync(stream, payload, cancellationToken);
    return Encoding.UTF8.GetString(payload);
}

static async Task WriteTestPipeFrameAsync(
    Stream stream,
    string message,
    CancellationToken cancellationToken)
{
    var payload = Encoding.UTF8.GetBytes(message);
    var header = new byte[sizeof(int)];
    BinaryPrimitives.WriteInt32LittleEndian(header, payload.Length);
    await stream.WriteAsync(header, cancellationToken);
    await stream.WriteAsync(payload, cancellationToken);
    await stream.FlushAsync(cancellationToken);
}

static async Task ReadTestPipeExactlyAsync(
    Stream stream,
    Memory<byte> buffer,
    CancellationToken cancellationToken)
{
    var offset = 0;
    while (offset < buffer.Length)
    {
        var read = await stream.ReadAsync(buffer[offset..], cancellationToken);
        if (read == 0)
        {
            throw new EndOfStreamException("The hardware test pipe closed before a complete frame.");
        }

        offset += read;
    }
}

static async Task NamedPipeRoundtripAsync()
{
    var pipeName = $"a0-camera-stitcher-simulated-{Guid.NewGuid():N}";
    await using var server = new NamedPipeCameraAgentServer(pipeName);
    server.Start();
    var client = new NamedPipeCameraAgentClient(pipeName);

    foreach (var operation in new[]
             {
                 CameraAgentProtocol.Operations.Status,
                 CameraAgentProtocol.Operations.Inventory,
                 CameraAgentProtocol.Operations.PreviewPlaceholder,
             })
    {
        var response = await client.SendAsync(CameraAgentProtocolCodec.CreateRequest(operation));
        Check.True(response.Success, $"The {operation} request should succeed.");
        Check.Equal(CameraAgentProtocol.Marker, response.Marker);
        Check.Equal("Simulated", response.Payload.GetProperty("marker").GetString());
    }

    const string invalidJson =
        "{\"schemaVersion\":\"a0.camera-agent.simulated.v999\",\"simulation\":true,\"marker\":\"Simulated\",\"requestId\":\"invalid-version\",\"operation\":\"status\",\"payload\":{}}";
    var rejectionJson = await client.SendRawAsync(invalidJson);
    var rejection = CameraAgentProtocolCodec.DeserializeResponse(rejectionJson);
    Check.False(rejection.Success, "An unknown schema version must be rejected by the pipe server.");
    Check.Equal("ProtocolRejected", rejection.ResultCode);
    Check.Equal("UnsupportedSchemaVersion", rejection.Payload.GetProperty("rejectionCode").GetString());

    var nonSimulationJson =
        $"{{\"schemaVersion\":\"{CameraAgentProtocol.SchemaVersion}\",\"simulation\":false,\"marker\":\"Simulated\",\"requestId\":\"invalid-mode\",\"operation\":\"status\",\"payload\":{{}}}}";
    var modeRejection = CameraAgentProtocolCodec.DeserializeResponse(
        await client.SendRawAsync(nonSimulationJson));
    Check.False(modeRejection.Success, "A non-simulation request must be rejected by the pipe server.");
    Check.Equal("SimulationRequired", modeRejection.Payload.GetProperty("rejectionCode").GetString());

    var overlongRequestIdJson =
        $"{{\"schemaVersion\":\"{CameraAgentProtocol.SchemaVersion}\",\"simulation\":true,\"marker\":\"Simulated\",\"requestId\":\"{new string('x', 129)}\",\"operation\":\"status\",\"payload\":{{}}}}";
    var requestIdRejection = CameraAgentProtocolCodec.DeserializeResponse(
        await client.SendRawAsync(overlongRequestIdJson));
    Check.False(requestIdRejection.Success, "An invalid request ID must receive a safe rejection.");
    Check.Equal("rejected", requestIdRejection.RequestId);
    Check.Equal("InvalidRequestId", requestIdRejection.Payload.GetProperty("rejectionCode").GetString());

    var wrongMarkerJson =
        $"{{\"schemaVersion\":\"{CameraAgentProtocol.SchemaVersion}\",\"simulation\":true,\"marker\":\"Hardware\",\"requestId\":\"invalid-marker\",\"operation\":\"status\",\"payload\":{{}}}}";
    var markerRejection = CameraAgentProtocolCodec.DeserializeResponse(
        await client.SendRawAsync(wrongMarkerJson));
    Check.False(markerRejection.Success, "A wrong marker must be rejected by the pipe server.");
    Check.Equal("SimulationMarkerRequired", markerRejection.Payload.GetProperty("rejectionCode").GetString());

    await HardwareNamedPipeRoundtripAsync();
}

static async Task DurableSequentialSuccessAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        var source = new DeterministicSimulatedCaptureSource();
        var coordinator = new DurableSimulatedCaptureCoordinator(root, source);
        Check.Equal(0, (await coordinator.InitializeAsync()).Count);

        var transactionId = Guid.NewGuid();
        var result = await coordinator.ExecuteAsync(transactionId);
        Check.Equal(SimulatedTransactionState.Complete, result.State);
        Check.SequenceEqual(
            new[]
            {
                SimulatedTransactionState.Idle,
                SimulatedTransactionState.CaptureA,
                SimulatedTransactionState.PersistA,
                SimulatedTransactionState.CaptureB,
                SimulatedTransactionState.PersistB,
                SimulatedTransactionState.Complete,
            },
            result.TransitionHistory);
        Check.Equal(2, result.Originals.Count);
        Check.Equal(1, source.GetCaptureCount("CAM-A"));
        Check.Equal(1, source.GetCaptureCount("CAM-B"));
        Check.Equal(0, result.AutomaticRetryCount);

        foreach (var alias in new[] { "CAM-A", "CAM-B" })
        {
            var path = coordinator.GetOriginalPath(transactionId, alias);
            Check.True(path.EndsWith(".simulated", StringComparison.OrdinalIgnoreCase), "The artifact extension must be simulated.");
            Check.True(File.Exists(path), $"The retained {alias} original should exist.");
            var content = await File.ReadAllTextAsync(path);
            Check.True(content.Contains("Simulated", StringComparison.Ordinal), "The artifact content must be visibly simulated.");
            Check.False(content.Contains("JFIF", StringComparison.Ordinal), "The artifact must not resemble a JPEG payload.");
        }
    });
}

static async Task DurableSequentialPairStabilityAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        var source = new DeterministicSimulatedCaptureSource();
        var coordinator = new DurableSimulatedCaptureCoordinator(root, source);
        await coordinator.InitializeAsync();

        var transactionIds = new List<Guid>();
        for (var index = 0; index < 100; index++)
        {
            var transactionId = Guid.NewGuid();
            transactionIds.Add(transactionId);
            var result = await coordinator.ExecuteAsync(transactionId);
            Check.Equal(SimulatedTransactionState.Complete, result.State);
            Check.SequenceEqual(
                new[]
                {
                    SimulatedTransactionState.Idle,
                    SimulatedTransactionState.CaptureA,
                    SimulatedTransactionState.PersistA,
                    SimulatedTransactionState.CaptureB,
                    SimulatedTransactionState.PersistB,
                    SimulatedTransactionState.Complete,
                },
                result.TransitionHistory);
            Check.SequenceEqual(new[] { "CAM-A", "CAM-B" }, result.Originals.Select(original => original.Alias));
            Check.Equal(0, result.AutomaticRetryCount);
        }

        Check.Equal(100, source.GetCaptureCount("CAM-A"));
        Check.Equal(100, source.GetCaptureCount("CAM-B"));
        foreach (var transactionId in transactionIds)
        {
            Check.True(File.Exists(coordinator.GetOriginalPath(transactionId, "CAM-A")), "CAM-A original is missing from the 100-pair run.");
            Check.True(File.Exists(coordinator.GetOriginalPath(transactionId, "CAM-B")), "CAM-B original is missing from the 100-pair run.");
        }

        var restarted = new DurableSimulatedCaptureCoordinator(
            root,
            new DeterministicSimulatedCaptureSource());
        Check.Equal(0, (await restarted.InitializeAsync()).Count);
    });
}

static async Task LiveViewStopFailureIsDurableAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        var transactionId = Guid.NewGuid();
        ISimulatedTransactionService service = new SimulationFoundationService(root);

        var failed = await service.ExecuteAsync(
            transactionId,
            SimulatedWorkflowScenario.FailLiveViewStop);

        Check.Equal(transactionId, failed.TransactionId);
        Check.Equal(SimulatedTransactionState.FailedPartial, failed.State);
        Check.Equal("LiveViewStopFailed", failed.TerminalReason);
        Check.Equal(0, failed.RetainedOriginalAliases.Count);

        var source = new DeterministicSimulatedCaptureSource();
        var coordinator = new DurableSimulatedCaptureCoordinator(root, source);
        var journal = await coordinator.LoadAsync(transactionId);
        Check.SequenceEqual(
            new[]
            {
                SimulatedTransactionState.Idle,
                SimulatedTransactionState.FailedPartial,
            },
            journal.TransitionHistory);
        Check.Equal(0, journal.Originals.Count);
        Check.Equal(0, journal.AutomaticRetryCount);
        Check.Equal(0, source.GetCaptureCount("CAM-A"));
        Check.Equal(0, source.GetCaptureCount("CAM-B"));

        ISimulatedTransactionService restarted = new SimulationFoundationService(root);
        var discovered = await restarted.InitializeAsync();
        Check.Equal(1, discovered.Count);
        Check.Equal(transactionId, discovered[0].TransactionId);
        Check.Equal(SimulatedTransactionState.FailedPartial, discovered[0].State);
        Check.Equal("LiveViewStopFailed", discovered[0].TerminalReason);

        await Check.ThrowsAsync<InvalidOperationException>(() =>
            restarted.ExecuteAsync(transactionId, SimulatedWorkflowScenario.Success));
    });
}

static async Task PartialFailureAndNoRetryAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        var source = new DeterministicSimulatedCaptureSource(failAlias: "CAM-B");
        var coordinator = new DurableSimulatedCaptureCoordinator(root, source);
        await coordinator.InitializeAsync();

        var transactionId = Guid.NewGuid();
        var result = await coordinator.ExecuteAsync(transactionId);
        Check.Equal(SimulatedTransactionState.FailedPartial, result.State);
        Check.Equal("CaptureOrPersistenceFailure", result.TerminalReason);
        Check.Equal(1, result.Originals.Count);
        Check.Equal("CAM-A", result.Originals[0].Alias);
        Check.True(File.Exists(coordinator.GetOriginalPath(transactionId, "CAM-A")), "CAM-A must be retained.");
        Check.False(File.Exists(coordinator.GetOriginalPath(transactionId, "CAM-B")), "CAM-B must not be invented.");
        Check.Equal(1, source.GetCaptureCount("CAM-A"));
        Check.Equal(1, source.GetCaptureCount("CAM-B"));
        Check.Equal(0, result.AutomaticRetryCount);

        await Check.ThrowsAsync<InvalidOperationException>(() => coordinator.ExecuteAsync(transactionId));
        Check.Equal(1, source.GetCaptureCount("CAM-A"));
        Check.Equal(1, source.GetCaptureCount("CAM-B"));
    });
}

static async Task LegacyAcknowledgementJournalAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        var transactionId = Guid.NewGuid();
        var first = new DurableSimulatedCaptureCoordinator(root, new DeterministicSimulatedCaptureSource());
        await first.InitializeAsync();
        await Check.ThrowsAsync<SimulatedProcessCrashException>(() =>
            first.ExecuteAsync(transactionId, SimulatedCrashPoint.AfterPersistA));
        var journalPath = Path.Combine(root, transactionId.ToString("N"), "transaction.json");
        var originalPath = first.GetOriginalPath(transactionId, "CAM-A");
        var originalBytes = await File.ReadAllBytesAsync(originalPath);
        var node = System.Text.Json.Nodes.JsonNode.Parse(await File.ReadAllTextAsync(journalPath))!.AsObject();
        node.Remove("operatingMode");
        node.Remove("requiredCameraAliases");
        var acknowledged = DateTimeOffset.Parse("2026-08-08T01:57:51.1843917+09:00");
        node["attentionAcknowledgedAtUtc"] = acknowledged.ToString("O");
        await File.WriteAllTextAsync(journalPath, node.ToJsonString());

        var source = new DeterministicSimulatedCaptureSource();
        var restarted = new DurableSimulatedCaptureCoordinator(root, source);
        var recovered = await restarted.InitializeAsync();
        Check.Equal(1, recovered.Count);
        Check.Equal(SimulatedTransactionState.FailedPartial, recovered[0].State);
        Check.Equal<DateTimeOffset?>(acknowledged, recovered[0].AttentionAcknowledgedAtUtc);
        Check.Equal<DateTimeOffset?>(acknowledged, (await restarted.LoadAsync(transactionId)).AttentionAcknowledgedAtUtc);
        Check.SequenceEqual(originalBytes, await File.ReadAllBytesAsync(originalPath));
        var terminalBytes = await File.ReadAllBytesAsync(journalPath);
        Check.Equal(1, (await restarted.InitializeAsync()).Count);
        Check.SequenceEqual(terminalBytes, await File.ReadAllBytesAsync(journalPath));
        await Check.ThrowsAsync<InvalidOperationException>(() => restarted.ExecuteAsync(transactionId));

        node = System.Text.Json.Nodes.JsonNode.Parse(await File.ReadAllTextAsync(journalPath))!.AsObject();
        node["attentionAcknowledgedAtUtc"] = null;
        await File.WriteAllTextAsync(journalPath, node.ToJsonString());
        Check.Equal<DateTimeOffset?>(null, (await restarted.LoadAsync(transactionId)).AttentionAcknowledgedAtUtc);
        node["attentionAcknowledgedAtUtc"] = "invalid-date";
        await File.WriteAllTextAsync(journalPath, node.ToJsonString());
        await Check.ThrowsAsync<JsonException>(() => restarted.InitializeAsync());
        node.Remove("attentionAcknowledgedAtUtc");
        node["unrecognizedSafetyOverride"] = true;
        await File.WriteAllTextAsync(journalPath, node.ToJsonString());
        await Check.ThrowsAsync<JsonException>(() => restarted.InitializeAsync());
        Check.Equal(0, source.GetCaptureCount("CAM-A"));
        Check.Equal(0, source.GetCaptureCount("CAM-B"));
        Check.SequenceEqual(originalBytes, await File.ReadAllBytesAsync(originalPath));
    });
}

static async Task CrashRestartRecoveryAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        var firstSource = new DeterministicSimulatedCaptureSource();
        var firstCoordinator = new DurableSimulatedCaptureCoordinator(root, firstSource);
        await firstCoordinator.InitializeAsync();
        var transactionId = Guid.NewGuid();

        await Check.ThrowsAsync<SimulatedProcessCrashException>(() =>
            firstCoordinator.ExecuteAsync(transactionId, SimulatedCrashPoint.AfterPersistA));
        var interrupted = await firstCoordinator.LoadAsync(transactionId);
        Check.Equal(SimulatedTransactionState.PersistA, interrupted.State);
        Check.Equal(1, interrupted.Originals.Count);
        Check.True(File.Exists(firstCoordinator.GetOriginalPath(transactionId, "CAM-A")), "CAM-A must survive the crash.");

        var restartedSource = new DeterministicSimulatedCaptureSource();
        var restartedCoordinator = new DurableSimulatedCaptureCoordinator(root, restartedSource);
        await Check.ThrowsAsync<InvalidOperationException>(() =>
            restartedCoordinator.ExecuteAsync(Guid.NewGuid()));
        Check.Equal(0, restartedSource.GetCaptureCount("CAM-A"));
        Check.Equal(0, restartedSource.GetCaptureCount("CAM-B"));

        var recovered = await restartedCoordinator.InitializeAsync();
        Check.Equal(1, recovered.Count);
        Check.Equal(SimulatedTransactionState.FailedPartial, recovered[0].State);
        Check.Equal("RestartDetectedIncompleteTransaction", recovered[0].TerminalReason);
        Check.Equal(0, restartedSource.GetCaptureCount("CAM-A"));
        Check.Equal(0, restartedSource.GetCaptureCount("CAM-B"));
        Check.True(File.Exists(restartedCoordinator.GetOriginalPath(transactionId, "CAM-A")), "Recovery must preserve CAM-A.");
        Check.False(File.Exists(restartedCoordinator.GetOriginalPath(transactionId, "CAM-B")), "Recovery must not recapture CAM-B.");

        await Check.ThrowsAsync<InvalidOperationException>(() => restartedCoordinator.ExecuteAsync(transactionId));
        Check.Equal(0, restartedSource.GetCaptureCount("CAM-A"));
        Check.Equal(0, restartedSource.GetCaptureCount("CAM-B"));
    });
}

static async Task WorkflowServiceBoundaryAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        ISimulatedTransactionService service = new SimulationFoundationService(root);
        Check.Equal(0, (await service.InitializeAsync()).Count);

        var state = await service.ExecuteAsync(Guid.NewGuid(), SimulatedWorkflowScenario.FailCaptureB);
        Check.True(state.Simulation, "The application-facing state must be explicitly simulated.");
        Check.Equal("Simulated", state.Marker);
        Check.Equal(SimulatedTransactionState.FailedPartial, state.State);
        Check.True(state.IsTerminal, "A controlled partial failure must be terminal.");
        Check.SequenceEqual(new[] { "CAM-A" }, state.RetainedOriginalAliases);
    });
}

static async Task CrossCoordinatorOwnershipAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        var firstSource = new BlockingSimulatedCaptureSource();
        var secondSource = new DeterministicSimulatedCaptureSource();
        var firstCoordinator = new DurableSimulatedCaptureCoordinator(root, firstSource);
        var secondCoordinator = new DurableSimulatedCaptureCoordinator(root, secondSource);
        await firstCoordinator.InitializeAsync();
        var transactionId = Guid.NewGuid();

        var firstRun = firstCoordinator.ExecuteAsync(transactionId);
        await firstSource.CaptureStarted.AwaitAsync();
        try
        {
            await Check.ThrowsAsync<InvalidOperationException>(() =>
                secondCoordinator.ExecuteAsync(transactionId));
        }
        finally
        {
            firstSource.ReleaseCapture();
        }

        var completed = await firstRun;
        Check.Equal(SimulatedTransactionState.Complete, completed.State);
        Check.Equal(1, firstSource.GetCaptureCount("CAM-A"));
        Check.Equal(1, firstSource.GetCaptureCount("CAM-B"));
        Check.Equal(0, secondSource.GetCaptureCount("CAM-A"));
        Check.Equal(0, secondSource.GetCaptureCount("CAM-B"));
    });
}

static async Task PartialArtifactRecoveryAsync()
{
    await WithTemporaryRootAsync(async root =>
    {
        var transactionId = Guid.NewGuid();
        var transactionDirectory = Path.Combine(root, transactionId.ToString("N"));
        Directory.CreateDirectory(transactionDirectory);
        var partialPath = Path.Combine(transactionDirectory, "transaction.json.interrupted.partial");
        await File.WriteAllTextAsync(
            partialPath,
            "Simulated - interrupted journal bytes retained for diagnosis");

        var source = new DeterministicSimulatedCaptureSource();
        var coordinator = new DurableSimulatedCaptureCoordinator(root, source);
        var recovered = await coordinator.InitializeAsync();
        Check.Equal(1, recovered.Count);
        Check.Equal(SimulatedTransactionState.FailedPartial, recovered[0].State);
        Check.Equal("RestartDetectedPartialArtifact", recovered[0].TerminalReason);
        Check.Equal(0, recovered[0].AutomaticRetryCount);
        Check.True(File.Exists(partialPath), "The interrupted partial artifact must remain available for diagnosis.");
        Check.Equal(0, source.GetCaptureCount("CAM-A"));
        Check.Equal(0, source.GetCaptureCount("CAM-B"));

        await Check.ThrowsAsync<InvalidOperationException>(() => coordinator.ExecuteAsync(transactionId));
        Check.Equal(0, source.GetCaptureCount("CAM-A"));
        Check.Equal(0, source.GetCaptureCount("CAM-B"));
    });
}

static async Task WithTemporaryRootAsync(Func<string, Task> test)
{
    var parent = Path.Combine(Path.GetTempPath(), "A0CameraStitcher-M3-FoundationTests");
    var root = Path.Combine(parent, Guid.NewGuid().ToString("N"));
    Directory.CreateDirectory(root);
    try
    {
        await test(root);
    }
    finally
    {
        if (Directory.Exists(root))
        {
            Directory.Delete(root, recursive: true);
        }
    }
}

// ---------------------------------------------------------------------------
// Dual binding v1 (ADR-0025, Issue #62). Every one of these drives the real
// codec against the simulated agent, so a change to either side that breaks the
// wire contract shows up here rather than on the screen.
// ---------------------------------------------------------------------------

static DualBindingSessionClient BindingClient(
    SimulatedDualBindingOptions? options,
    out SimulatedDualBindingAgent agent)
{
    agent = new SimulatedDualBindingAgent(options);
    return new DualBindingSessionClient(new SimulatedDualBindingAgentTransport(agent));
}

static async Task<DualBindingSessionClient> BoundToBothAliasesAsync(
    SimulatedDualBindingOptions? options,
    Action<SimulatedDualBindingAgent>? inspect = null)
{
    var client = BindingClient(options, out var agent);
    await client.BeginBindingAsync();
    await client.StartCandidateLiveViewAsync(0);
    await client.GetCandidateLiveViewFrameAsync(0);
    await client.ConfirmAliasAsync(0, DualBindingCameraAgentProtocol.CameraAliasA);
    await client.StartCandidateLiveViewAsync(1);
    await client.GetCandidateLiveViewFrameAsync(1);
    await client.ConfirmAliasAsync(1, DualBindingCameraAgentProtocol.CameraAliasB);
    inspect?.Invoke(agent);
    return client;
}

static async Task DualBindingCandidateCardinalityAsync()
{
    foreach (var count in new[] { 0, 1, 3 })
    {
        var client = BindingClient(new SimulatedDualBindingOptions { CandidateCount = count }, out _);
        var reply = await client.BeginBindingAsync();
        Check.False(reply.Succeeded, $"{count} candidates must not start a binding session.");
        Check.Equal("CandidateCountNotTwo", reply.Refusal!.ResultCode);
        Check.Equal(string.Empty, client.SessionId);
        Check.False(client.IsReady, "A refused begin-binding must never be Ready.");
    }

    var two = BindingClient(null, out _);
    var accepted = await two.BeginBindingAsync();
    Check.True(accepted.Succeeded, "Exactly two candidates must start a binding session.");
    Check.Equal(32, two.SessionId.Length);
    Check.SequenceEqual(new[] { 0, 1 }, two.CandidateOrdinals);

    foreach (var style in new[] { SimulatedSourceObjectTokenStyle.Duplicate, SimulatedSourceObjectTokenStyle.Empty })
    {
        var client = BindingClient(new SimulatedDualBindingOptions { SourceObjectTokenStyle = style }, out _);
        var reply = await client.BeginBindingAsync();
        Check.False(reply.Succeeded, $"{style} source objects must not start a binding session.");
    }
}

static async Task DualBindingFiveOperationsReachReadyAsync()
{
    var responses = new List<string>();
    var agent = new SimulatedDualBindingAgent();
    var transport = new RecordingHardwareTransport(request =>
    {
        var response = agent.Handle(request);
        responses.Add(response);
        return response;
    });
    var client = new DualBindingSessionClient(transport);

    var begun = await client.BeginBindingAsync();
    Check.True(begun.Succeeded, "begin-binding must succeed with two candidates.");

    Check.True((await client.StartCandidateLiveViewAsync(0)).Succeeded, "Live View must start.");
    var frame = await client.GetCandidateLiveViewFrameAsync(0);
    Check.True(frame.Succeeded, "A running Live View must produce a frame.");
    Check.Equal(4096, frame.Value!.Frame.Length);
    Check.Equal(frame.Value.FrameBytes, frame.Value.Frame.Length);

    Check.True(
        (await client.ConfirmAliasAsync(0, DualBindingCameraAgentProtocol.CameraAliasA)).Succeeded,
        "The first alias must confirm.");
    Check.True((await client.StartCandidateLiveViewAsync(1)).Succeeded, "The second Live View must start.");
    Check.True((await client.GetCandidateLiveViewFrameAsync(1)).Succeeded,
        "The second candidate must return a current frame.");
    Check.True(
        (await client.ConfirmAliasAsync(1, DualBindingCameraAgentProtocol.CameraAliasB)).Succeeded,
        "The second alias must confirm.");

    var completed = await client.CompleteBindingAsync();
    Check.True(completed.Succeeded, "A fully assigned and quiesced binding must complete.");
    Check.True(client.IsReady, "A completed binding must be Ready.");
    Check.Equal(2, client.Evidence.Count);
    Check.SequenceEqual(
        DualBindingCameraAgentProtocol.OrderedAliases,
        client.Evidence.Select(evidence => evidence.CameraAlias).OrderBy(alias => alias, StringComparer.Ordinal));
    Check.True(
        client.Evidence.All(evidence => evidence.ProviderVersion == 1 && evidence.ConfirmedAtUtc.Length > 0),
        "Every evidence record must name its provider version and confirmation time.");

    // ADR-0025 excludes these because publishing any of them would re-create the belief that the
    // app knows which physical body it is talking to.
    foreach (var response in responses)
    {
        Check.False(
            response.Contains("simulated-source-object", StringComparison.Ordinal),
            "No binding response may carry an SDK source object token.");
    }

    Check.False(
        responses[^1].Contains("frameBase64", StringComparison.Ordinal),
        "A completed binding must publish no preview.");
    Check.False(
        responses[^1].Contains("candidateOrdinal", StringComparison.Ordinal),
        "A completed binding must publish no candidate ordinal as evidence.");
}

static async Task DualBindingActivationIsExplicitAsync()
{
    var client = await BoundToBothAliasesAsync(null);
    Check.True((await client.CompleteBindingAsync()).Succeeded,
        "The binding must reach Ready before capture activation.");
    Check.False(client.CaptureHostActivated,
        "complete-binding alone must not retire the freshness/cancellation pipe.");
    Check.Equal(null, await client.VerifyBindingIsCurrentAsync());

    var activated = await client.ActivateCaptureAsync();
    Check.True(activated.Succeeded && activated.Value!.CaptureHostActivated,
        "The explicit activation response must authorize the capture-pipe transition.");
    Check.True(client.CaptureHostActivated,
        "The client must remember that the binding pipe is retired.");
    var afterActivation = await client.VerifyBindingIsCurrentAsync();
    Check.Equal("CaptureAlreadyActivated", afterActivation!.ResultCode);
}

static async Task DualBindingActivationExpiresWithProcessAsync()
{
    var agent = new SimulatedDualBindingAgent();
    var transport = new ProcessGenerationHardwareTransport(agent.Handle);
    var client = new DualBindingSessionClient(transport);

    Check.True((await client.BeginBindingAsync()).Succeeded, "The first process must start binding.");
    Check.True((await client.StartCandidateLiveViewAsync(0)).Succeeded, "CAM-A Live View must start.");
    Check.True((await client.GetCandidateLiveViewFrameAsync(0)).Succeeded,
        "CAM-A must return a current frame.");
    Check.True((await client.ConfirmAliasAsync(0, DualBindingCameraAgentProtocol.CameraAliasA)).Succeeded,
        "CAM-A must bind.");
    Check.True((await client.StartCandidateLiveViewAsync(1)).Succeeded, "CAM-B Live View must start.");
    Check.True((await client.GetCandidateLiveViewFrameAsync(1)).Succeeded,
        "CAM-B must return a current frame.");
    Check.True((await client.ConfirmAliasAsync(1, DualBindingCameraAgentProtocol.CameraAliasB)).Succeeded,
        "CAM-B must bind.");
    Check.True((await client.CompleteBindingAsync()).Succeeded, "The first process binding must be Ready.");
    Check.True((await client.ActivateCaptureAsync()).Succeeded, "The first process must activate capture.");
    Check.True(client.CaptureHostActivated, "The acknowledged process generation must remain active.");

    transport.ExitAndReplaceProcess();
    Check.False(client.CaptureHostActivated,
        "Activation from an exited process generation must never authorize its replacement.");
    var stale = await client.VerifyBindingIsCurrentAsync();
    Check.Equal("SessionMismatch", stale!.ResultCode);
    Check.True(stale.RequiresRebinding, "An Agent generation change must require a fresh visual binding.");
    Check.Equal(DualBindingSessionState.Invalid, client.State);
    Check.Equal(DualBindingInvalidationReason.AgentRestart, client.InvalidationReason);
    Check.Equal(string.Empty, client.SessionId);

    var rebound = await client.BeginBindingAsync();
    Check.True(rebound.Succeeded, "A fresh binding may start against the replacement process.");
}

static async Task DualBindingCancellationAsync()
{
    var client = BindingClient(null, out var agent);
    await client.BeginBindingAsync();
    await client.StartCandidateLiveViewAsync(0);

    var cancelled = await client.CancelBindingAsync();
    Check.True(cancelled.Succeeded && cancelled.Value!.SdkSessionEnded,
        "Cancellation must confirm complete SDK cleanup.");
    Check.Equal(1, agent.EndBindingSessionCount);
    Check.Equal(0, agent.ActiveLiveViewCount);
    Check.Equal(string.Empty, client.SessionId);
    Check.Equal(DualBindingSessionState.None, client.State);
    Check.Equal(0, client.Assignments.Count);
    Check.Equal(0, client.Evidence.Count);

    var second = await client.CancelBindingAsync();
    Check.Equal("NoBindingSession", second.Refusal!.ResultCode);
    Check.Equal(1, agent.EndBindingSessionCount);

    var failed = BindingClient(
        new SimulatedDualBindingOptions { FailEndBindingSession = true },
        out var failingAgent);
    await failed.BeginBindingAsync();
    await failed.StartCandidateLiveViewAsync(0);
    var refusal = await failed.CancelBindingAsync();
    Check.Equal("BindingCleanupFailed", refusal.Refusal!.ResultCode);
    Check.Equal(1, failingAgent.EndBindingSessionCount);
    Check.Equal(string.Empty, failed.SessionId);
    Check.Equal(DualBindingSessionState.Invalid, failed.State);
    Check.Equal(DualBindingInvalidationReason.SdkError, failed.InvalidationReason);
}

static async Task DualBindingRefusesDuplicateAssignmentsAsync()
{
    var client = BindingClient(null, out _);
    await client.BeginBindingAsync();
    await client.StartCandidateLiveViewAsync(0);
    await client.GetCandidateLiveViewFrameAsync(0);
    await client.ConfirmAliasAsync(0, DualBindingCameraAgentProtocol.CameraAliasA);

    await client.StartCandidateLiveViewAsync(1);
    await client.GetCandidateLiveViewFrameAsync(1);

    var duplicateAlias = await client.ConfirmAliasAsync(1, DualBindingCameraAgentProtocol.CameraAliasA);
    Check.False(duplicateAlias.Succeeded, "CAM-A must not be assigned twice.");
    Check.Equal("AliasAlreadyAssigned", duplicateAlias.Refusal!.ResultCode);

    var duplicateCandidate = await client.ConfirmAliasAsync(0, DualBindingCameraAgentProtocol.CameraAliasB);
    Check.False(duplicateCandidate.Succeeded, "One candidate must not take both aliases.");
    Check.Equal("CandidateAlreadyAssigned", duplicateCandidate.Refusal!.ResultCode);

    // The session is still usable after either refusal: the operator just picks again.
    Check.False(client.RequiresRebinding, "A duplicate assignment must not force a re-binding.");
    Check.True(
        (await client.ConfirmAliasAsync(1, DualBindingCameraAgentProtocol.CameraAliasB)).Succeeded,
        "The remaining candidate must still be assignable.");
}

static async Task DualBindingShowsOneLiveViewAtATimeAsync()
{
    var client = BindingClient(null, out var agent);
    await client.BeginBindingAsync();

    await client.StartCandidateLiveViewAsync(0);
    Check.Equal(1, agent.ActiveLiveViewCount);
    Check.Equal(0, client.ActiveLiveViewOrdinal);

    await client.StartCandidateLiveViewAsync(1);
    Check.Equal(1, agent.ActiveLiveViewCount);
    Check.Equal(1, client.ActiveLiveViewOrdinal);
    Check.Equal(0, agent.ConcurrentLiveViewViolationCount);

    var stale = await client.GetCandidateLiveViewFrameAsync(0);
    Check.False(stale.Succeeded, "The candidate that stopped streaming must not produce a frame.");
    Check.Equal("LiveViewNotActive", stale.Refusal!.ResultCode);

    await client.GetCandidateLiveViewFrameAsync(1);
    await client.ConfirmAliasAsync(1, DualBindingCameraAgentProtocol.CameraAliasA);
    Check.Equal(null, client.ActiveLiveViewOrdinal);

    var reopened = await client.StartCandidateLiveViewAsync(1);
    Check.False(reopened.Succeeded, "An assigned candidate's Live View must not reopen.");
    Check.Equal("CandidateAlreadyAssigned", reopened.Refusal!.ResultCode);
    Check.Equal(0, agent.ActiveLiveViewCount);
}

static async Task DualBindingLiveViewRefusalsMirrorAgentStateAsync()
{
    var client = BindingClient(null, out var agent);
    await client.BeginBindingAsync();
    await client.StartCandidateLiveViewAsync(1);
    await client.GetCandidateLiveViewFrameAsync(1);
    await client.ConfirmAliasAsync(1, DualBindingCameraAgentProtocol.CameraAliasA);
    await client.StartCandidateLiveViewAsync(0);

    var assigned = await client.StartCandidateLiveViewAsync(1);
    Check.Equal("CandidateAlreadyAssigned", assigned.Refusal!.ResultCode);
    Check.Equal(0, client.ActiveLiveViewOrdinal);
    Check.Equal(1, agent.ActiveLiveViewCount);

    foreach (var options in new[]
    {
        new SimulatedDualBindingOptions { FailStopLiveView = true },
        new SimulatedDualBindingOptions { FailCloseCandidateSessionOnLiveViewSwitch = true },
    })
    {
        var invalidated = BindingClient(options, out _);
        await invalidated.BeginBindingAsync();
        await invalidated.StartCandidateLiveViewAsync(0);

        var refused = await invalidated.StartCandidateLiveViewAsync(1);
        Check.False(refused.Succeeded, "A failed switch must be refused.");
        Check.Equal(DualBindingSessionState.Invalid, invalidated.State);
        Check.Equal(DualBindingInvalidationReason.SdkError, invalidated.InvalidationReason);
        Check.Equal(null, invalidated.ActiveLiveViewOrdinal);
        Check.True(invalidated.RequiresRebinding, "An invalid Agent state must require re-binding.");
    }

    var startFailed = BindingClient(
        new SimulatedDualBindingOptions { FailStartLiveView = true }, out _);
    await startFailed.BeginBindingAsync();
    var refusedStart = await startFailed.StartCandidateLiveViewAsync(0);
    Check.Equal("LiveViewStartFailed", refusedStart.Refusal!.ResultCode);
    Check.Equal(null, startFailed.ActiveLiveViewOrdinal);
    Check.False(startFailed.RequiresRebinding, "A start refusal without invalidation remains retryable.");
}

static async Task DualBindingQuiesceFailureNeverReachesReadyAsync()
{
    var client = await BoundToBothAliasesAsync(
        new SimulatedDualBindingOptions { FailCloseCandidateSession = true });

    var completed = await client.CompleteBindingAsync();
    Check.False(completed.Succeeded, "A body whose SDK session would not close must not complete.");
    Check.Equal("CandidateNotQuiesced", completed.Refusal!.ResultCode);
    Check.False(client.IsReady, "A binding with an unquiesced body must never be Ready.");
    Check.True(completed.Refusal.RequiresRebinding, "The operator must be told to re-bind.");

    var stuck = BindingClient(new SimulatedDualBindingOptions { FailStopLiveView = true }, out _);
    await stuck.BeginBindingAsync();
    await stuck.StartCandidateLiveViewAsync(0);
    await stuck.GetCandidateLiveViewFrameAsync(0);
    var quiesce = await stuck.ConfirmAliasAsync(0, DualBindingCameraAgentProtocol.CameraAliasA);
    Check.False(quiesce.Succeeded, "A Live View that will not stop must be reported at confirm time.");
    Check.Equal("QuiesceIncomplete", quiesce.Refusal!.ResultCode);
    Check.False(stuck.IsReady, "A body that may still be streaming must never reach Ready.");
}

static async Task DualBindingTypedInvalidationForcesRebindAsync()
{
    var reasons = new[]
    {
        DualBindingInvalidationReason.AgentRestart,
        DualBindingInvalidationReason.UsbReconnect,
        DualBindingInvalidationReason.CameraCountChanged,
        DualBindingInvalidationReason.TopologyChanged,
        DualBindingInvalidationReason.SdkManagerRecreated,
        DualBindingInvalidationReason.SdkError,
    };

    foreach (var reason in reasons)
    {
        SimulatedDualBindingAgent? captured = null;
        var client = await BoundToBothAliasesAsync(null, agent => captured = agent);
        captured!.RaiseInvalidation(reason);

        var completed = await client.CompleteBindingAsync();
        Check.False(completed.Succeeded, $"{reason} must stop the binding from completing.");
        Check.Equal("BindingInvalidated", completed.Refusal!.ResultCode);
        Check.Equal(reason, completed.Refusal.InvalidationReason);
        Check.True(client.RequiresRebinding, $"{reason} must require a re-binding.");
        Check.Equal(reason, client.InvalidationReason);
        Check.False(client.IsReady, $"{reason} must clear Ready, so capture cannot start.");

        // Nothing from the invalidated session survives: not the assignments, not the preview,
        // not the evidence.
        Check.Equal(0, client.Assignments.Count);
        Check.Equal(0, client.Evidence.Count);
        Check.Equal(null, client.ActiveLiveViewOrdinal);
    }
}

static async Task DualBindingRestartRefusesTheOldSessionAsync()
{
    var first = new SimulatedDualBindingAgent();
    var client = new DualBindingSessionClient(new SimulatedDualBindingAgentTransport(first));
    await client.BeginBindingAsync();
    var oldSessionId = client.SessionId;
    Check.Equal(32, oldSessionId.Length);

    // A restarted Agent holds no session at all, whatever id the client still remembers.
    var restarted = new SimulatedDualBindingAgent();
    var afterRestart = new DualBindingSessionClient(new SimulatedDualBindingAgentTransport(restarted));
    var raw = restarted.Handle(
        DualBindingCameraAgentProtocolCodec.CreateStartLiveViewRequest("r-1", oldSessionId, 0));
    Check.True(
        raw.Contains("\"resultCode\":\"SessionMismatch\"", StringComparison.Ordinal),
        "A restarted Agent must refuse the session the previous one issued.");

    // And the client refuses locally before the wire when it holds no session of its own, so the
    // operator is not shown "re-bind" for something that was never bound.
    var withoutSession = await afterRestart.StartCandidateLiveViewAsync(0);
    Check.False(withoutSession.Succeeded, "An unbound client must refuse a session-scoped request.");
    Check.Equal("NoBindingSession", withoutSession.Refusal!.ResultCode);
    Check.False(afterRestart.RequiresRebinding, "Never having bound is not the same as needing a re-bind.");
}

static async Task DualBindingRebindStartsCleanAsync()
{
    SimulatedDualBindingAgent? captured = null;
    var client = await BoundToBothAliasesAsync(null, agent => captured = agent);
    var firstSessionId = client.SessionId;
    captured!.RaiseInvalidation(DualBindingInvalidationReason.UsbReconnect);
    await client.CompleteBindingAsync();
    Check.True(client.RequiresRebinding, "The invalidated session must require a re-binding.");

    var rebound = await client.BeginBindingAsync();
    Check.True(rebound.Succeeded, "Re-binding after an invalidation must start a usable session.");
    Check.False(
        string.Equals(client.SessionId, firstSessionId, StringComparison.Ordinal),
        "A re-binding must produce a session ID the old one cannot be mistaken for.");
    Check.Equal(DualBindingInvalidationReason.None, client.InvalidationReason);
    Check.Equal(0, client.Assignments.Count);
    Check.False(client.RequiresRebinding, "A fresh session must not still be asking for a re-binding.");

    await client.StartCandidateLiveViewAsync(0);
    await client.GetCandidateLiveViewFrameAsync(0);
    await client.ConfirmAliasAsync(0, DualBindingCameraAgentProtocol.CameraAliasA);
    await client.StartCandidateLiveViewAsync(1);
    await client.GetCandidateLiveViewFrameAsync(1);
    await client.ConfirmAliasAsync(1, DualBindingCameraAgentProtocol.CameraAliasB);
    Check.True((await client.CompleteBindingAsync()).Succeeded, "The re-bound session must complete.");
    Check.True(client.IsReady, "The re-bound session must reach Ready.");
}

static async Task DualBindingPreviewBoundsAsync()
{
    var empty = BindingClient(new SimulatedDualBindingOptions { LiveViewFrameBytes = 0 }, out _);
    await empty.BeginBindingAsync();
    await empty.StartCandidateLiveViewAsync(0);
    var unavailable = await empty.GetCandidateLiveViewFrameAsync(0);
    Check.False(unavailable.Succeeded, "An empty frame must be reported as unavailable.");
    Check.Equal("LiveViewFrameUnavailable", unavailable.Refusal!.ResultCode);

    var oversize = BindingClient(
        new SimulatedDualBindingOptions
        {
            LiveViewFrameBytes = DualBindingCameraAgentProtocol.MaximumLiveViewFrameBytes + 1,
        },
        out _);
    await oversize.BeginBindingAsync();
    await oversize.StartCandidateLiveViewAsync(0);
    var tooLarge = await oversize.GetCandidateLiveViewFrameAsync(0);
    Check.False(tooLarge.Succeeded, "A frame above the bound must be refused, not truncated.");
    Check.Equal("LiveViewFrameTooLarge", tooLarge.Refusal!.ResultCode);

    // The largest allowed preview is the case that breaks a client which reuses the request-side
    // 256 KiB bound for responses: base64 pushes it to roughly 342 KB, so a too-tight response
    // bound would reject exactly the frames nobody checks by hand.
    var atBound = new SimulatedDualBindingAgent(new SimulatedDualBindingOptions
    {
        LiveViewFrameBytes = DualBindingCameraAgentProtocol.MaximumLiveViewFrameBytes,
    });
    var client = new DualBindingSessionClient(new SimulatedDualBindingAgentTransport(atBound));
    await client.BeginBindingAsync();
    await client.StartCandidateLiveViewAsync(0);
    var raw = atBound.Handle(
        DualBindingCameraAgentProtocolCodec.CreateFrameRequest("r-1", client.SessionId, 0));
    Check.True(
        Encoding.UTF8.GetByteCount(raw) > 256 * 1024,
        "The largest allowed preview response must exceed the request-side JSON bound.");
    Check.True(
        Encoding.UTF8.GetByteCount(raw) < 1024 * 1024,
        "The largest allowed preview response must still fit one pipe frame.");

    var accepted = await client.GetCandidateLiveViewFrameAsync(0);
    Check.True(accepted.Succeeded, "A frame exactly at the bound must be accepted.");
    Check.Equal(DualBindingCameraAgentProtocol.MaximumLiveViewFrameBytes, accepted.Value!.Frame.Length);
}

static Task DualBindingRejectsForeignEnvelopesAsync()
{
    var agent = new SimulatedDualBindingAgent();

    var v2Marker = """
        {"schemaVersion":"a0.camera-agent.hardware-dual-binding.v1","simulation":false,
        "marker":"Hardware","requestId":"r-1","operation":"begin-binding",
        "payload":{"cameraMode":"DualCamera"}}
        """.Replace("\r", string.Empty, StringComparison.Ordinal)
        .Replace("\n", string.Empty, StringComparison.Ordinal);
    Check.True(
        agent.Handle(v2Marker).Contains("DualBindingProtocolRequired", StringComparison.Ordinal),
        "A request carrying the Dual v2 marker must be refused.");

    var simulated = v2Marker
        .Replace("\"marker\":\"Hardware\"", "\"marker\":\"HardwareBinding\"", StringComparison.Ordinal)
        .Replace("\"simulation\":false", "\"simulation\":true", StringComparison.Ordinal);
    Check.True(
        agent.Handle(simulated).Contains("DualBindingProtocolRequired", StringComparison.Ordinal),
        "A simulated request must be refused by the hardware binding protocol.");

    Check.True(
        agent.Handle("{ not json").Contains("MalformedEnvelope", StringComparison.Ordinal),
        "A malformed envelope must be refused.");

    // A Dual v2 response must never deserialize as a binding response, or a wiring mistake would
    // surface as binding state instead of as an error.
    var v2Response = """
        {"schemaVersion":"a0.camera-agent.hardware-dual.v2","simulation":false,"marker":"Hardware",
        "requestId":"r-1","success":true,"resultCode":"DualCapabilities","payload":{}}
        """.Replace("\r", string.Empty, StringComparison.Ordinal)
        .Replace("\n", string.Empty, StringComparison.Ordinal);
    try
    {
        DualBindingCameraAgentProtocolCodec.DeserializeBeginBindingResponse(v2Response, "r-1");
        throw new InvalidOperationException("A Dual v2 response must not parse as a binding response.");
    }
    catch (HardwareProtocolViolationException exception)
    {
        Check.Equal("DualBindingProtocolRequired", exception.ErrorCode);
    }

    return Task.CompletedTask;
}

// ---------------------------------------------------------------------------
// Bound Live View (Issue #291, ADR-0035): a Live View while the binding is Ready.
// ---------------------------------------------------------------------------

// The session id used by the codec tests lives in BoundLiveViewTestIds (types follow the top-level statements).

static string BoundLiveViewResponse(
    string requestId,
    bool success,
    string resultCode,
    string payloadJson,
    string marker = "HardwareBinding",
    string schema = "a0.camera-agent.hardware-dual-bound-live-view.v1") =>
    $$"""{"schemaVersion":"{{schema}}","simulation":false,"marker":"{{marker}}","requestId":"{{requestId}}","success":{{(success ? "true" : "false")}},"resultCode":"{{resultCode}}","payload":{{payloadJson}}}""";

static async Task<(DualBindingSessionClient Session, DualBoundLiveViewClient Live, SimulatedDualBindingAgent Agent)>
    ReadyForBoundLiveViewAsync(SimulatedDualBindingOptions? options = null)
{
    SimulatedDualBindingAgent? captured = null;
    var session = await BoundToBothAliasesAsync(options, agent => captured = agent);
    var completed = await session.CompleteBindingAsync();
    Check.True(completed.Succeeded, "The binding must be Ready before a bound Live View.");
    return (session, new DualBoundLiveViewClient(session), captured!);
}

// Open sources over time, from the agent's own call log. A start adds one, a close removes one.
static int MaximumOpenBoundSources(IReadOnlyList<string> callLog)
{
    var open = 0;
    var maximum = 0;
    foreach (var entry in callLog)
    {
        if (entry.StartsWith("sdk-open:", StringComparison.Ordinal))
        {
            maximum = Math.Max(maximum, ++open);
        }
        else if (entry.StartsWith("sdk-close:", StringComparison.Ordinal))
        {
            open--;
        }
    }

    return maximum;
}

static Task DualBoundLiveViewCodecAsync()
{
    var start = DualBoundLiveViewProtocolCodec.CreateStartRequest(
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId, "CAM-A");
    using (var document = JsonDocument.Parse(start))
    {
        var root = document.RootElement;
        Check.Equal("a0.camera-agent.hardware-dual-bound-live-view.v1", root.GetProperty("schemaVersion").GetString());
        Check.Equal("HardwareBinding", root.GetProperty("marker").GetString());
        Check.Equal("start-bound-live-view", root.GetProperty("operation").GetString());
        Check.False(root.GetProperty("simulation").GetBoolean(), "A hardware request is never simulated.");
        Check.SequenceEqual(
            new[] { "sessionId", "cameraAlias" },
            root.GetProperty("payload").EnumerateObject().Select(property => property.Name));
    }

    using (var document = JsonDocument.Parse(DualBoundLiveViewProtocolCodec.CreateStopRequest(
        "r-2", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId)))
    {
        Check.Equal("stop-bound-live-view", document.RootElement.GetProperty("operation").GetString());
        Check.SequenceEqual(
            new[] { "sessionId" },
            document.RootElement.GetProperty("payload").EnumerateObject().Select(property => property.Name));
    }

    // The envelope marker belongs to the host the request is addressed to.
    using (var document = JsonDocument.Parse(DualBoundLiveViewProtocolCodec.CreateFrameRequest(
        "r-3", DualBoundLiveViewHost.Capture, BoundLiveViewTestIds.SessionId, "CAM-B")))
    {
        Check.Equal("Hardware", document.RootElement.GetProperty("marker").GetString());
        Check.Equal("get-bound-live-view-frame", document.RootElement.GetProperty("operation").GetString());
    }

    Check.ThrowsHardwareProtocol("UnknownCameraAlias", () =>
        DualBoundLiveViewProtocolCodec.CreateStartRequest(
            "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId, "CAM-C"));
    Check.ThrowsHardwareProtocol("InvalidSessionId", () =>
        DualBoundLiveViewProtocolCodec.CreateStopRequest("r-1", DualBoundLiveViewHost.Binding, "not-a-session"));
    Check.ThrowsHardwareProtocol("InvalidRequestId", () =>
        DualBoundLiveViewProtocolCodec.CreateStopRequest("bad id", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId));

    var liveStarted = $$"""{"sessionId":"{{BoundLiveViewTestIds.SessionId}}","cameraAlias":"CAM-A","state":"Live","captureAdmissionRemainingMs":123456}""";
    var accepted = DualBoundLiveViewProtocolCodec.DeserializeStartResponse(
        BoundLiveViewResponse("r-1", true, "BoundLiveViewStarted", liveStarted),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId, "CAM-A");
    Check.True(accepted.Succeeded, "A well-formed start response is accepted.");
    Check.Equal(123456L, accepted.Value!.CaptureAdmissionRemainingMs!.Value);

    var withoutRemaining = DualBoundLiveViewProtocolCodec.DeserializeStartResponse(
        BoundLiveViewResponse("r-1", true, "BoundLiveViewStarted",
            $$"""{"sessionId":"{{BoundLiveViewTestIds.SessionId}}","cameraAlias":"CAM-A","state":"Live"}"""),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId, "CAM-A");
    Check.True(withoutRemaining.Value!.CaptureAdmissionRemainingMs is null,
        "A response without the admission time reports it as unknown, not as zero.");

    Check.ThrowsHardwareProtocol("InvalidPayload", () => DualBoundLiveViewProtocolCodec.DeserializeStartResponse(
        BoundLiveViewResponse("r-1", true, "BoundLiveViewStarted",
            $$"""{"sessionId":"{{BoundLiveViewTestIds.SessionId}}","cameraAlias":"CAM-A","state":"Live","captureAdmissionRemainingMs":-1}"""),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId, "CAM-A"));
    Check.ThrowsHardwareProtocol("ForgedBindingResponse", () => DualBoundLiveViewProtocolCodec.DeserializeStartResponse(
        BoundLiveViewResponse("r-1", true, "BoundLiveViewStarted",
            $$"""{"sessionId":"{{BoundLiveViewTestIds.SessionId}}","cameraAlias":"CAM-A","state":"Closed"}"""),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId, "CAM-A"));
    Check.ThrowsHardwareProtocol("ForgedBindingResponse", () => DualBoundLiveViewProtocolCodec.DeserializeStartResponse(
        BoundLiveViewResponse("r-1", true, "BoundLiveViewStarted", liveStarted),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId, "CAM-B"));
    Check.ThrowsHardwareProtocol("SessionIdMismatch", () => DualBoundLiveViewProtocolCodec.DeserializeStartResponse(
        BoundLiveViewResponse("r-1", true, "BoundLiveViewStarted", liveStarted),
        "r-1", DualBoundLiveViewHost.Binding, "fedcba9876543210fedcba9876543210", "CAM-A"));
    Check.ThrowsHardwareProtocol("RequestIdMismatch", () => DualBoundLiveViewProtocolCodec.DeserializeStartResponse(
        BoundLiveViewResponse("r-9", true, "BoundLiveViewStarted", liveStarted),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId, "CAM-A"));
    // Another host's marker, and the binding schema, never parse as a bound Live View response.
    Check.ThrowsHardwareProtocol("DualBoundLiveViewProtocolRequired", () => DualBoundLiveViewProtocolCodec.DeserializeStartResponse(
        BoundLiveViewResponse("r-1", true, "BoundLiveViewStarted", liveStarted, marker: "Hardware"),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId, "CAM-A"));
    Check.ThrowsHardwareProtocol("DualBoundLiveViewProtocolRequired", () => DualBoundLiveViewProtocolCodec.DeserializeStartResponse(
        BoundLiveViewResponse("r-1", true, "BoundLiveViewStarted", liveStarted,
            schema: "a0.camera-agent.hardware-dual-binding.v1"),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId, "CAM-A"));

    var frameBytes = new byte[] { 1, 2, 3, 4 };
    string FramePayload(int declared, string base64) =>
        $$"""{"sessionId":"{{BoundLiveViewTestIds.SessionId}}","cameraAlias":"CAM-B","frameBytes":{{declared}},"frameBase64":"{{base64}}"}""";
    var frame = DualBoundLiveViewProtocolCodec.DeserializeFrameResponse(
        BoundLiveViewResponse("r-1", true, "BoundLiveViewFrame", FramePayload(4, Convert.ToBase64String(frameBytes))),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId, "CAM-B");
    Check.SequenceEqual(frameBytes, frame.Value!.Frame);
    foreach (var (declared, base64, label) in new[]
    {
        (5, Convert.ToBase64String(frameBytes), "a declared length that is not the decoded length"),
        (0, string.Empty, "an empty frame"),
        (4, "***", "invalid base64"),
        (262145, Convert.ToBase64String(new byte[262145]), "a frame over the preview bound"),
    })
    {
        Check.ThrowsHardwareProtocol("InvalidPayload", () => DualBoundLiveViewProtocolCodec.DeserializeFrameResponse(
            BoundLiveViewResponse("r-1", true, "BoundLiveViewFrame", FramePayload(declared, base64)),
            "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId, "CAM-B"));
        _ = label;
    }

    var closed = DualBoundLiveViewProtocolCodec.DeserializeStopResponse(
        BoundLiveViewResponse("r-1", true, "BoundLiveViewStopped",
            $$"""{"sessionId":"{{BoundLiveViewTestIds.SessionId}}","liveViewStopped":true,"sdkSourceClosed":true,"wasOpen":false}"""),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId);
    Check.True(closed.Value!.ConfirmedClosed && !closed.Value.WasOpen, "A stop that closed both halves is confirmed.");
    var halfClosed = DualBoundLiveViewProtocolCodec.DeserializeStopResponse(
        BoundLiveViewResponse("r-1", true, "BoundLiveViewStopped",
            $$"""{"sessionId":"{{BoundLiveViewTestIds.SessionId}}","liveViewStopped":true,"sdkSourceClosed":false,"wasOpen":true}"""),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId);
    Check.False(halfClosed.Value!.ConfirmedClosed, "A stop that left the SDK source open is not confirmed.");
    // The stop command failed but the source was closed: closed is claimed only when the stop is confirmed.
    var sourceClosedOnly = DualBoundLiveViewProtocolCodec.DeserializeStopResponse(
        BoundLiveViewResponse("r-1", true, "BoundLiveViewStopped",
            $$"""{"sessionId":"{{BoundLiveViewTestIds.SessionId}}","liveViewStopped":false,"sdkSourceClosed":true,"wasOpen":true}"""),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId);
    Check.False(sourceClosedOnly.Value!.ConfirmedClosed, "A closed source without a confirmed stop is not confirmed.");
    Check.True(sourceClosedOnly.Value.SdkSourceClosed && !sourceClosedOnly.Value.LiveViewStopped && sourceClosedOnly.Value.WasOpen,
        "Each reported flag is kept as reported.");
    var stopFailed = DualBoundLiveViewProtocolCodec.DeserializeStopResponse(
        BoundLiveViewResponse("r-1", false, "BindingInvalidated",
            $$"""{"sessionId":"{{BoundLiveViewTestIds.SessionId}}","state":"Invalid","invalidationReason":"SdkError","liveViewStopped":false,"sdkSourceClosed":true,"wasOpen":true}"""),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId);
    Check.True(stopFailed.Value is null && stopFailed.Refusal!.RequiresRebinding,
        "A refused stop carries no stop result; it asks for a new binding.");

    var invalidated = DualBoundLiveViewProtocolCodec.DeserializeFrameResponse(
        BoundLiveViewResponse("r-1", false, "BindingInvalidated",
            $$"""{"sessionId":"{{BoundLiveViewTestIds.SessionId}}","state":"Invalid","invalidationReason":"UsbReconnect"}"""),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId, "CAM-A");
    Check.True(invalidated.Refusal!.RequiresRebinding, "An invalidation requires a fresh binding.");
    Check.Equal(DualBindingInvalidationReason.UsbReconnect, invalidated.Refusal.InvalidationReason);

    var expired = DualBoundLiveViewProtocolCodec.DeserializeStopResponse(
        DualBoundLiveViewProtocolCodec.CreateBindingHostExpiredResponse(
            "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId),
        "r-1", DualBoundLiveViewHost.Binding, BoundLiveViewTestIds.SessionId);
    Check.Equal("BindingHostExpired", expired.Refusal!.ResultCode);
    Check.True(expired.Refusal.RequiresRebinding, "A local host-expired refusal in this schema requires re-binding.");
    return Task.CompletedTask;
}

static async Task DualBoundLiveViewOpenStreamStopAsync()
{
    var (_, live, agent) = await ReadyForBoundLiveViewAsync();
    Check.Equal(DualBoundLiveViewState.ConfirmedClosed, live.State);

    var started = await live.StartAsync("CAM-A");
    Check.True(started.Succeeded, "A Ready binding must open CAM-A's Live View.");
    Check.Equal("CAM-A", started.Value!.CameraAlias);
    Check.Equal(400_000L, started.Value.CaptureAdmissionRemainingMs!.Value);
    Check.Equal(DualBoundLiveViewState.Live, live.State);
    Check.Equal("CAM-A", live.LiveAlias ?? string.Empty);

    var frame = await live.GetFrameAsync("CAM-A");
    Check.True(frame.Succeeded, "CAM-A's Live View must return a frame.");
    Check.Equal(4096, frame.Value!.FrameBytes);

    // The other camera is not Live: refused here, without a request.
    var logLengthBefore = agent.BoundLiveViewCallLog.Count;
    var other = await live.GetFrameAsync("CAM-B");
    Check.Equal("BoundLiveViewNotActive", other.Refusal!.ResultCode);
    Check.Equal(logLengthBefore, agent.BoundLiveViewCallLog.Count);

    var stopped = await live.StopAsync();
    Check.True(stopped.Value!.ConfirmedClosed && stopped.Value.WasOpen, "The stop must confirm both halves.");
    Check.Equal(DualBoundLiveViewState.ConfirmedClosed, live.State);
    Check.SequenceEqual(
        new[] { "start:CAM-A", "sdk-open:CAM-A", "frame:CAM-A", "stop", "sdk-close:CAM-A" },
        agent.BoundLiveViewCallLog);

    // A stop with nothing open is answered, not an error (idempotent).
    var again = await live.StopAsync();
    Check.True(again.Value!.ConfirmedClosed && !again.Value.WasOpen, "A second stop confirms and reports nothing was open.");
}

static async Task DualBoundLiveViewNeverHasTwoOpenAsync()
{
    var (_, live, agent) = await ReadyForBoundLiveViewAsync();
    Check.True((await live.StartAsync("CAM-A")).Succeeded, "CAM-A must open.");

    var lengthBefore = agent.BoundLiveViewCallLog.Count;
    var implicitSwitch = await live.StartAsync("CAM-B");
    Check.Equal("BoundLiveViewAlreadyOpen", implicitSwitch.Refusal!.ResultCode);
    Check.Equal(lengthBefore, agent.BoundLiveViewCallLog.Count);
    Check.Equal(0, agent.BoundLiveViewAlreadyOpenRefusalCount);

    Check.True((await live.StopAsync()).Value!.ConfirmedClosed, "CAM-A must stop and be confirmed first.");
    Check.True((await live.StartAsync("CAM-B")).Succeeded, "CAM-B opens after CAM-A's stop was confirmed.");
    Check.Equal(2, agent.BoundLiveViewOpenCount);
    Check.True(MaximumOpenBoundSources(agent.BoundLiveViewCallLog) <= 1,
        "At most one SDK source may be open at any time: " + string.Join(",", agent.BoundLiveViewCallLog));
    Check.Equal(0, agent.BoundLiveViewAlreadyOpenRefusalCount);
}

static async Task DualBoundLiveViewRefusalsAsync()
{
    // An SDK exception on start ends the SDK session and invalidates the binding.
    var (session, live, agent) = await ReadyForBoundLiveViewAsync(
        new SimulatedDualBindingOptions { FailBoundLiveViewStartAlias = "CAM-B" });
    var failed = await live.StartAsync("CAM-B");
    Check.Equal("BindingInvalidated", failed.Refusal!.ResultCode);
    Check.Equal(DualBindingInvalidationReason.SdkError, failed.Refusal.InvalidationReason);
    Check.Equal(DualBoundLiveViewState.Invalidated, live.State);
    Check.Equal(DualBindingSessionState.Invalid, session.State);
    var lengthAfterFailure = agent.BoundLiveViewCallLog.Count;
    var retried = await live.StartAsync("CAM-A");
    Check.False(retried.Succeeded, "Nothing opens on an invalidated binding.");
    Check.Equal(lengthAfterFailure, agent.BoundLiveViewCallLog.Count);

    // A frame that is not there yet (no SDK exception) leaves the Live View open and the state Live.
    var (_, emptyLive, emptyAgent) = await ReadyForBoundLiveViewAsync(
        new SimulatedDualBindingOptions { EmptyBoundLiveViewFramesAfterStart = 2 });
    Check.True((await emptyLive.StartAsync("CAM-A")).Succeeded, "CAM-A must open.");
    for (var attempt = 0; attempt < 2; attempt++)
    {
        var empty = await emptyLive.GetFrameAsync("CAM-A");
        Check.Equal("LiveViewFrameUnavailable", empty.Refusal!.ResultCode);
        Check.Equal(DualBoundLiveViewState.Live, emptyLive.State);
    }

    Check.True((await emptyLive.GetFrameAsync("CAM-A")).Succeeded, "The third request gets the first frame.");
    Check.Equal(emptyAgent.OpenBoundLiveViewAlias ?? string.Empty, "CAM-A");

    // Refusals decided before the SDK are not "maybe open".
    var (_, shortLive, shortAgent) = await ReadyForBoundLiveViewAsync(
        new SimulatedDualBindingOptions { BoundHostRemainingMs = 10_000 });
    var shortRefusal = await shortLive.StartAsync("CAM-A");
    Check.Equal("HostLifetimeInsufficient", shortRefusal.Refusal!.ResultCode);
    Check.Equal(DualBoundLiveViewState.ConfirmedClosed, shortLive.State);
    Check.Equal(0, shortAgent.BoundLiveViewOpenCount);

    // Not Ready: refused locally, nothing sent.
    var session2 = BindingClient(null, out var agent2);
    await session2.BeginBindingAsync();
    var notReady = await new DualBoundLiveViewClient(session2).StartAsync("CAM-A");
    Check.Equal("BindingNotReady", notReady.Refusal!.ResultCode);
    Check.Equal(0, agent2.BoundLiveViewCallLog.Count);
}

static async Task DualBoundLiveViewClosedMeansConfirmedAsync()
{
    // The stop reports the source still open: not closed, and nothing starts on top of it.
    var (_, live, agent) = await ReadyForBoundLiveViewAsync(
        new SimulatedDualBindingOptions { BoundLiveViewStopLeavesSourceOpen = true });
    Check.True((await live.StartAsync("CAM-A")).Succeeded, "CAM-A must open.");
    var stopped = await live.StopAsync();
    Check.False(stopped.Value!.ConfirmedClosed, "The source is still open.");
    Check.Equal(DualBoundLiveViewState.MaybeOpen, live.State);
    var lengthBefore = agent.BoundLiveViewCallLog.Count;
    var blocked = await live.StartAsync("CAM-B");
    Check.Equal("BoundLiveViewAlreadyOpen", blocked.Refusal!.ResultCode);
    Check.Equal(lengthBefore, agent.BoundLiveViewCallLog.Count);
    var close = await live.CloseAsync();
    Check.False(close.Confirmed, "Close reports what the Agent reported: not confirmed.");
    Check.True(live.MayBeOpen, "An unconfirmed stop keeps the client from saying everything is closed.");

    // An SDK failure while stopping invalidates the binding.
    var (session, failingLive, _) = await ReadyForBoundLiveViewAsync(
        new SimulatedDualBindingOptions { FailStopBoundLiveView = true });
    Check.True((await failingLive.StartAsync("CAM-A")).Succeeded, "CAM-A must open.");
    var failedStop = await failingLive.StopAsync();
    Check.Equal("BindingInvalidated", failedStop.Refusal!.ResultCode);
    Check.Equal(DualBoundLiveViewState.Invalidated, failingLive.State);
    Check.Equal(DualBindingSessionState.Invalid, session.State);
    Check.False((await failingLive.CloseAsync()).Confirmed, "A lost binding is never reported as closed.");
}

static async Task DualBoundLiveViewCloseSendsNothingWhenNeverOpenedAsync()
{
    var (_, live, agent) = await ReadyForBoundLiveViewAsync();
    var neverOpened = await live.CloseAsync();
    Check.True(neverOpened.Confirmed && !neverOpened.RequestSent, "Nothing opened, nothing to confirm, nothing sent.");
    Check.Equal(0, agent.BoundLiveViewCallLog.Count);

    Check.True((await live.StartAsync("CAM-A")).Succeeded, "CAM-A must open.");
    var closed = await live.CloseAsync();
    Check.True(closed.Confirmed && closed.RequestSent, "An open Live View is stopped and confirmed.");
    var lengthAfterClose = agent.BoundLiveViewCallLog.Count;
    var closedAgain = await live.CloseAsync();
    Check.True(closedAgain.Confirmed && !closedAgain.RequestSent, "After a confirmed stop nothing more is sent.");
    Check.Equal(lengthAfterClose, agent.BoundLiveViewCallLog.Count);
}

static async Task DualBoundLiveViewBlocksActivationUntilStoppedAsync()
{
    var (session, live, agent) = await ReadyForBoundLiveViewAsync();
    Check.True((await live.StartAsync("CAM-A")).Succeeded, "CAM-A must open.");

    // The Agent's own guard against a client that got the order wrong. The binding stays Ready.
    var early = await session.ActivateCaptureAsync();
    Check.Equal("BoundLiveViewOpen", early.Refusal!.ResultCode);
    Check.False(session.CaptureHostActivated, "A refused activation must not retire the binding pipe.");
    Check.True(session.IsReady, "A refused activation leaves the binding Ready.");
    Check.False(agent.CaptureHostActivated, "The Agent did not hand over to the capture host.");

    Check.True((await live.CloseAsync()).Confirmed, "The stop must be confirmed.");
    var activated = await session.ActivateCaptureAsync();
    Check.True(activated.Succeeded, "After a confirmed stop the activation goes through.");

    // The binding pipe is retired: bound Live View requests are refused here, not sent to it.
    var lengthBefore = agent.BoundLiveViewCallLog.Count;
    var afterActivation = await live.StartAsync("CAM-B");
    Check.Equal("CaptureAlreadyActivated", afterActivation.Refusal!.ResultCode);
    Check.Equal(lengthBefore, agent.BoundLiveViewCallLog.Count);
}

static async Task DualBoundLiveViewRejectsForeignMarkersAsync()
{
    var (session, live, agent) = await ReadyForBoundLiveViewAsync();

    // A request addressed to the capture host's marker is refused by the binding host.
    var wrongHost = agent.Handle(DualBoundLiveViewProtocolCodec.CreateStartRequest(
        "r-1", DualBoundLiveViewHost.Capture, session.SessionId, "CAM-A"));
    Check.True(wrongHost.Contains("DualBoundLiveViewProtocolRequired", StringComparison.Ordinal),
        "The binding host must refuse the capture host's marker.");
    Check.Equal(0, agent.BoundLiveViewOpenCount);

    // An extra field is refused, not ignored.
    var extra = DualBoundLiveViewProtocolCodec.CreateStopRequest(
            "r-2", DualBoundLiveViewHost.Binding, session.SessionId)
        .Replace("\"payload\":{", "\"payload\":{\"frameBase64\":\"AAAA\",", StringComparison.Ordinal);
    Check.True(agent.Handle(extra).Contains("DualBoundLiveViewProtocolRequired", StringComparison.Ordinal),
        "A payload field outside the operation must be refused.");

    // Binding operations are unaffected while a bound Live View is open.
    Check.True((await live.StartAsync("CAM-A")).Succeeded, "CAM-A must open.");
    Check.Equal(null, await session.VerifyBindingIsCurrentAsync());
    Check.True(session.IsReady, "The freshness probe leaves the binding Ready.");
}

static async Task DualBoundLiveViewExitedAgentAsync()
{
    var agent = new SimulatedDualBindingAgent();
    var transport = new ProcessGenerationHardwareTransport(agent.Handle);
    var session = new DualBindingSessionClient(transport);
    Check.True((await session.BeginBindingAsync()).Succeeded, "The first process must start binding.");
    foreach (var (ordinal, alias) in new[] { (0, "CAM-A"), (1, "CAM-B") })
    {
        Check.True((await session.StartCandidateLiveViewAsync(ordinal)).Succeeded, $"{alias} candidate Live View must start.");
        Check.True((await session.GetCandidateLiveViewFrameAsync(ordinal)).Succeeded, $"{alias} candidate must return a frame.");
        Check.True((await session.ConfirmAliasAsync(ordinal, alias)).Succeeded, $"{alias} must bind.");
    }

    Check.True((await session.CompleteBindingAsync()).Succeeded, "The binding must be Ready.");
    var live = new DualBoundLiveViewClient(session);
    Check.True((await live.StartAsync("CAM-A")).Succeeded, "CAM-A must open.");

    transport.ExitAndReplaceProcess();
    var stop = await live.StopAsync();
    Check.Equal("BindingHostExpired", stop.Refusal!.ResultCode);
    Check.Equal(DualBoundLiveViewState.Invalidated, live.State);
    Check.False((await live.CloseAsync()).Confirmed, "A lost binding is never reported as closed.");
    Check.False((await live.StartAsync("CAM-B")).Succeeded, "Nothing opens on a replaced process.");
}

static class BoundLiveViewTestIds
{
    /// <summary>32 hex characters, not all zero: the shape of a real binding session id.</summary>
    public const string SessionId = "0123456789abcdef0123456789abcdef";
}

sealed class RecordingHardwareTransport(
    Func<string, string> responseFactory) : IHardwareCameraAgentTransport
{
    public int RequestCount { get; private set; }

    public Task<string> SendAsync(
        string requestJson,
        CancellationToken cancellationToken = default)
    {
        cancellationToken.ThrowIfCancellationRequested();
        ++RequestCount;
        return Task.FromResult(responseFactory(requestJson));
    }
}

sealed class ProcessGenerationHardwareTransport(
    Func<string, string> responseFactory) : IHardwareCameraAgentTransport, IHardwareCameraAgentProcessLifetime
{
    private long _generation = 1;
    private bool _alive = true;

    public long CurrentProcessGeneration => _generation;

    public bool IsProcessGenerationAlive(long processGeneration) =>
        _alive && processGeneration == _generation;

    public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default)
    {
        cancellationToken.ThrowIfCancellationRequested();
        if (!_alive)
        {
            throw new IOException("The simulated process has exited.");
        }
        return Task.FromResult(responseFactory(requestJson));
    }

    public void ExitAndReplaceProcess()
    {
        _alive = false;
        _generation++;
        _alive = true;
    }
}

sealed class TestTransactionIdConverter : JsonConverter<Guid>
{
    public override Guid Read(ref Utf8JsonReader reader, Type typeToConvert, JsonSerializerOptions options) =>
        Guid.ParseExact(reader.GetString()!, "N");

    public override void Write(Utf8JsonWriter writer, Guid value, JsonSerializerOptions options) =>
        writer.WriteStringValue(value.ToString("N"));
}

static class Check
{
    public static void True(bool condition, string message)
    {
        if (!condition)
        {
            throw new InvalidOperationException(message);
        }
    }

    public static void False(bool condition, string message) => True(!condition, message);

    public static void Equal<T>(T expected, T actual)
    {
        if (!EqualityComparer<T>.Default.Equals(expected, actual))
        {
            throw new InvalidOperationException($"Expected '{expected}', actual '{actual}'.");
        }
    }

    public static void SequenceEqual<T>(IEnumerable<T> expected, IEnumerable<T> actual)
    {
        if (!expected.SequenceEqual(actual))
        {
            throw new InvalidOperationException(
                $"Expected sequence '{string.Join(",", expected)}', actual '{string.Join(",", actual)}'.");
        }
    }

    public static void ThrowsProtocol(string expectedErrorCode, Action action)
    {
        try
        {
            action();
        }
        catch (ProtocolViolationException exception)
        {
            Equal(expectedErrorCode, exception.ErrorCode);
            return;
        }

        throw new InvalidOperationException($"Expected protocol error '{expectedErrorCode}'.");
    }

    public static void ThrowsHardwareProtocol(string expectedErrorCode, Action action)
    {
        try
        {
            action();
        }
        catch (HardwareProtocolViolationException exception)
        {
            Equal(expectedErrorCode, exception.ErrorCode);
            return;
        }

        throw new InvalidOperationException($"Expected hardware protocol error '{expectedErrorCode}'.");
    }

    public static async Task ThrowsAsync<TException>(Func<Task> action)
        where TException : Exception
    {
        try
        {
            await action();
        }
        catch (TException)
        {
            return;
        }

        throw new InvalidOperationException($"Expected exception {typeof(TException).Name}.");
    }

    public static void Throws<TException>(Action action)
        where TException : Exception
    {
        try
        {
            action();
        }
        catch (TException)
        {
            return;
        }

        throw new InvalidOperationException($"Expected exception {typeof(TException).Name}.");
    }
}

sealed class BlockingSimulatedCaptureSource : ISimulatedCaptureSource
{
    private readonly TaskCompletionSource _captureStarted = new(TaskCreationOptions.RunContinuationsAsynchronously);
    private readonly TaskCompletionSource _releaseCapture = new(TaskCreationOptions.RunContinuationsAsynchronously);
    private readonly ConcurrentDictionary<string, int> _captureCounts = new(StringComparer.Ordinal);

    public Task CaptureStarted => _captureStarted.Task;

    public async ValueTask<SimulatedCaptureContent> CaptureAsync(
        string alias,
        Guid transactionId,
        CancellationToken cancellationToken)
    {
        _captureCounts.AddOrUpdate(alias, 1, static (_, count) => count + 1);
        if (alias == "CAM-A")
        {
            _captureStarted.TrySetResult();
            await _releaseCapture.Task.WaitAsync(cancellationToken);
        }

        return new SimulatedCaptureContent(
            $"Simulated{Environment.NewLine}" +
            $"transactionId={transactionId:N}{Environment.NewLine}" +
            $"alias={alias}{Environment.NewLine}" +
            "This is blocking test text, not a camera image.");
    }

    public int GetCaptureCount(string alias) =>
        _captureCounts.TryGetValue(alias, out var count) ? count : 0;

    public void ReleaseCapture() => _releaseCapture.TrySetResult();
}
