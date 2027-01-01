# Aba Schema da janela principal: Coluna, Tipo, Aceita nulo e, se a tabela tem uma, Chave primaria (a posicao da coluna nela),
# com 6 px a mais de cada lado do texto
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

from PyQt6.QtWidgets import QApplication, QProxyStyle, QStyle, QStyleFactory

from shared.i18n import tr
from ui import theme
from ui.table_model import TableModel

# grade do Schema: 6 px a mais de cada lado do texto, nas celulas e no cabecalho (igual nas 4 versoes)
SCHEMA_PAD = 6


class PaddedStyle(QProxyStyle):
    """Estilo do app com `pad` px a mais de cada lado do texto das celulas (grade do Schema).

    !T: Item views place the text PM_FocusFrameHMargin + 1 from each cell edge. The title moves by the header's style
    !T: sheet padding: PM_HeaderMargin (the header inherits this style) only widened the section (item 20, 07/12)
    """

    def __init__(self, pad: int) -> None:
        super().__init__(QStyleFactory.create(QApplication.style().name()))
        self.pad = pad

    def pixelMetric(self, metric, option=None, widget=None) -> int:  # noqa: N802 (Qt)
        value = super().pixelMetric(metric, option, widget)
        return value + self.pad if metric == QStyle.PixelMetric.PM_FocusFrameHMargin else value


class SchemaTab:
    """Aba Schema."""

    def _create_schema_page(self) -> None:
        self.schema_model = TableModel(self)
        self.schema_proxy, self.schema_table = self._create_table_view(self.schema_model, "a11y.schema")
        self.schema_table.setObjectName("schemaTable")  # a margem de cima (theme.py)
        self.schema_style = PaddedStyle(SCHEMA_PAD)  # !T: setStyle does not take ownership: kept on the window
        self.schema_style.setParent(self)
        self.schema_table.setStyle(self.schema_style)
        self.schema_table.horizontalHeader().setStyleSheet(  # titulo: o espaco das outras grades + 6 px de cada lado
            "QHeaderView::section {{ padding-left: {0}px; padding-right: {1}px; }}".format(theme.HEADER_X + SCHEMA_PAD, theme.ARROW_X - 8 + SCHEMA_PAD))

    def _show_schema(self) -> None:
        # titulos e nulidade traduzidos (Coluna / Tipo / Aceita nulo; Sim / Nao): as chaves e o YES/NO do backend nao
        # vao para a tela
        titles = {"column_name": tr("schema.column"), "column_type": tr("schema.type"), "null": tr("schema.nullable")}
        if self.loaded_schema and "key" in self.loaded_schema[0]:
            titles["key"] = tr("schema.key")
        answer = {"YES": tr("schema.yes"), "NO": tr("schema.no")}
        rows = [{titles[k]: answer.get(v, v) if k == "null" else v for k, v in column.items()} for column in self.loaded_schema]
        self.schema_model.set_rows(rows, list(titles.values()))
